#include "zombie_gpu_crowd.hpp"
#include "renderer.hpp"
#include "shader_program.hpp"
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <new>
#include <stdexcept>

namespace viewer {
namespace {
constexpr GLuint lanes = 128;
constexpr GLuint lists = 5; // Camera 0..3, then sun at level 3.
constexpr GLuint blocks(GLuint n) { return (n + lanes - 1) / lanes; }
}

ZombieGpuCrowd::ZombieGpuCrowd(Renderer& r, Mode mode, std::size_t frameCapacity)
    : renderer_(r), mode_(mode), capacity_(frameCapacity) {
    static_assert(sizeof(Actor) == 96 && offsetof(Actor, seconds) == 80 && offsetof(Actor, source) == 88);
    static_assert(sizeof(Command) == 20 && sizeof(Renderer::ZombieGPUInstance) == 100);
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major < 4 || (major == 4 && minor < 3))
        throw std::runtime_error("GPU crowd benchmark requires OpenGL 4.3");
    if (r.zombieGpuCrowd_ || r.zombieStream_ || !r.zombieSource_ || !frameCapacity)
        throw std::logic_error("GPU crowd requires a dedicated zombie renderer and frame range");

    const auto n = r.zombieRenderStates_.size();
    GLint64 limit = 0;
    glGetInteger64v(GL_MAX_SHADER_STORAGE_BLOCK_SIZE, &limit);
    if (!n || n > std::size_t(limit) / (lists * sizeof(Renderer::ZombieGPUInstance)))
        throw std::runtime_error("Crowd exceeds GPU instance buffer capacity");
    GLuint first = 0, block = 0;
    for (const auto& asset : r.zombieBatches_) {
        if (asset.lods.size() != 3 || asset.staging.empty())
            throw std::runtime_error("GPU crowd needs three LODs and instances for each model");
        Batch batch{first, GLuint(asset.staging.size()), block, {}};
        for (GLuint list=0; list<lists; ++list) {
            batch.commands[list] = GLuint(commands_.size());
            const auto& meshSet = list ? asset.lods[std::min(list, 3u)-1].model : asset.model;
            for (const auto& mesh : meshSet.meshes)
                commands_.push_back({GLuint(mesh.count), 0, 0, 0, GLuint(list*n + first)});
        }
        batch.commands[lists] = GLuint(commands_.size());
        batches_.push_back(batch);
        first += batch.count;
        block += blocks(batch.count);
    }
    if (commands_.empty() || capacity_ > std::size_t(limit) / (sizeof(Command) * commands_.size()))
        throw std::runtime_error("Invalid GPU crowd command history size");
    if (mode_ != Mode::RenderOnly) poses_.resize(n);
    // Each frame has independent indirect commands. Preserve them until the
    // benchmark drains so even the asynchronous path can audit every draw.
    std::vector<Command> history;
    history.reserve(commands_.size() * capacity_);
    for (std::size_t i=0; i<capacity_; ++i)
        history.insert(history.end(), commands_.begin(), commands_.end());
    program_ = createComputeProgram(r.shaderDirectory_ / "zombie_crowd.comp");
    try {
        glGenBuffers(BufferCount, buffers_);
        const auto allocate = [&](Buffer which, std::size_t bytes, const void* data = nullptr) {
            glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffers_[which]);
            glBufferData(GL_SHADER_STORAGE_BUFFER, GLsizeiptr(bytes), data, GL_DYNAMIC_COPY);
        };
        allocate(Actors, n * sizeof(Actor));
        allocate(Masks, block * lists * 4 * sizeof(GLuint));
        allocate(Samples, n * sizeof(glm::vec4));
        allocate(Poses, n * sizeof(glm::vec2));
        allocate(Instances, lists * n * sizeof(Renderer::ZombieGPUInstance));
        allocate(Commands, history.size() * sizeof(Command), history.data());
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
        r.checkErrors("GPU zombie buffers");
    } catch (...) {
        release();
        throw;
    }
    // The CPU's last camera slots can outlive a change of visibility while
    // GPU lists are active. Rebuild them on the first ordinary draw.
    for (auto& state : r.zombieRenderStates_) state.cameraSlot = -1;
    r.zombieGpuCrowd_ = this;
}

ZombieGpuCrowd::~ZombieGpuCrowd() {
    renderer_.zombieGpuCrowd_ = nullptr;
    release();
}

void ZombieGpuCrowd::release() noexcept {
    glDeleteBuffers(BufferCount, buffers_);
    glDeleteProgram(program_);
}

void ZombieGpuCrowd::changed(bool full, const std::vector<std::size_t>* ids) {
    if (fullUpload_ || (!full && (!ids || ids->empty()))) return;
    // The renderer acknowledges and clears the change list after this call.
    // Multiple updates before a draw can overlap, so refresh conservatively.
    if (full || mode_ != Mode::UpdateChanged || !pending_.empty() ||
        ids->size() == renderer_.zombieRenderStates_.size()) {
        fullUpload_ = true;
        pending_.clear();
    } else {
        pending_ = *ids;
    }
}

void ZombieGpuCrowd::upload() {
    const auto& r = renderer_;
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffers_[Actors]);
    const auto bytes = GLsizeiptr(r.zombieRenderStates_.size() * sizeof(Actor));
    // A partial write needs the previous contents and must wait for prior
    // readers. Let GL synchronize it, even on a shared-memory GPU.
    auto* mapped = static_cast<std::byte*>(glMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, bytes,
        GL_MAP_WRITE_BIT | (fullUpload_ ? GL_MAP_INVALIDATE_BUFFER_BIT : 0)));
    if (!mapped) throw std::runtime_error("Cannot map GPU crowd inputs");
    const auto write = [&](std::size_t id, std::size_t slot, const auto& batch) {
        const auto& state = r.zombieRenderStates_[id];
        if (state.ragdoll || state.wounded || state.severedJoint >= 0 ||
            state.clip > Renderer::ZombieRenderClip::Run || batch.removedPoses[state.local]) {
            glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
            throw std::logic_error("GPU benchmark only supports intact idle, walk and run actors");
        }
        const auto& actor = batch.staging[state.local];
        const auto& clip = batch.clipTimings[std::size_t(state.clip)];
        new (mapped + slot * sizeof(Actor)) Actor{actor.transform,
            {actor.clipFirstFrame, float(clip.frameCount), clip.duration, actor.phase},
            state.animationSeconds, GLuint(id), actor.bodyStains};
    };
    if (fullUpload_) {
        std::size_t slot = 0;
        for (const auto& batch : r.zombieBatches_)
            for (const auto id : batch.sourceIndices) write(id, slot++, batch);
    } else {
        for (const auto id : pending_) {
            const auto& state = r.zombieRenderStates_[id];
            write(id, batches_[state.asset].start + state.local, r.zombieBatches_[state.asset]);
        }
    }
    if (!glUnmapBuffer(GL_SHADER_STORAGE_BUFFER)) throw std::runtime_error("Invalidated GPU crowd inputs");
    uploadedActors_ += fullUpload_ ? r.zombieRenderStates_.size() : pending_.size();
    pending_.clear();
    fullUpload_ = false;
}

void ZombieGpuCrowd::prepare(const Frustum& camera, const Frustum* light, glm::vec3 eye, float projectionScale) {
    auto& r = renderer_;
    if (frame_ == capacity_) throw std::logic_error("GPU crowd exceeded frame capacity");
    if (r.playerAttributes_ || r.forestViewRange_ || r.sceneStats_.surfaces.active || !r.zombieCulling_ ||
        !r.zombieDistanceDetail_ || r.skipHighestDetail_ || !r.zombiePoseTransitions_.empty())
        throw std::logic_error("Unsupported GPU crowd benchmark settings");
    if (fullUpload_ || !pending_.empty()) upload();
    GLint previous = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previous);
    glUseProgram(program_);
    for (GLuint i=0; i<BufferCount; ++i) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, i, buffers_[i]);
    glUniform4f(0, eye.x, eye.y, eye.z, projectionScale);
    glUniform1f(1, r.zombieDrawDistance_);
    glUniform1i(2, light != nullptr);
    glUniform4fv(3, 6, glm::value_ptr(camera.planes_[0]));
    if (light) glUniform4fv(9, 6, glm::value_ptr(light->planes_[0]));
    for (int pass=0; pass<2; ++pass) {
        glUniform1i(15, pass);
        for (std::size_t i=0; i<batches_.size(); ++i) {
            const auto& batch = batches_[i];
            glUniform3ui(16, batch.start, batch.count, batch.block);
            if (!pass) {
                const auto& asset = r.zombieBatches_[i];
                const auto& bounds = asset.animationBounds;
                glUniform1f(17, asset.idleFrameBase);
                glUniform3fv(24, 1, glm::value_ptr((bounds.maximum + bounds.minimum) * .5f));
                glUniform3fv(25, 1, glm::value_ptr((bounds.maximum - bounds.minimum) * .5f));
            } else {
                auto offsets = batch.commands;
                for (auto& index : offsets) index += GLuint(frame_ * commands_.size());
                glUniform1uiv(18, GLsizei(offsets.size()), offsets.data());
            }
            glDispatchCompute(blocks(batch.count), 1, 1);
        }
        glMemoryBarrier(pass ? GL_COMMAND_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT |
                               GL_BUFFER_UPDATE_BARRIER_BIT | GL_SHADER_STORAGE_BARRIER_BIT
                             : GL_SHADER_STORAGE_BARRIER_BIT);
    }
    glUseProgram(GLuint(previous));
    for (GLuint i=0; i<BufferCount; ++i) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, i, 0);
    if (mode_ != Mode::RenderOnly) publish();
    ++frame_;
}

void ZombieGpuCrowd::publish() {
    auto& r = renderer_;
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffers_[Poses]);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, GLsizeiptr(poses_.size() * sizeof(glm::vec2)), poses_.data());
    const auto bytes = commands_.size() * sizeof(Command);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffers_[Commands]);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, GLintptr(frame_ * bytes), GLsizeiptr(bytes), commands_.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    // Exact current-frame poses in source order for traceZombieShot and
    // handoff to simulation. Never let a retired actor retain a camera pose.
    auto& stats = r.zombieRenderStats_;
    for (std::size_t id=0; id<poses_.size(); ++id) {
#if defined(__GNUC__) || defined(__clang__)
        if (id+20 < poses_.size()) __builtin_prefetch(&r.zombieSource_->instances[id+20].displayedAnimationFrame);
#endif
        auto& state = r.zombieRenderStates_[id];
        const auto& actor = r.zombieSource_->instances[id];
        const float frame = poses_[id].x, distance = poses_[id].y;
        if (frame < 0) {
            stats.distanceCulled += frame == -2;
            state.displayedFrame = -1;
            if (actor.displayedAnimationFrame != -1) {
                actor.displayedAnimationFrame = -1;
                ++stats.poseRetirements;
            }
            continue;
        }
        state.displayedFrame = frame;
        state.displayedDistance = distance;
        r.nextDisplayedZombieSources_.push_back(id);
        if (actor.displayedAnimationFrame != frame || actor.displayedAnimationClip != int(state.clip)) {
            actor.displayedAnimationFrame = frame;
            actor.displayedAnimationClip = int(state.clip);
            ++stats.posePublications;
        }
    }
    r.displayedZombieSources_.swap(r.nextDisplayedZombieSources_);
}

void ZombieGpuCrowd::draw(bool shadow) {
    auto& r = renderer_;
    if (shadow) r.selectBasicShader();
    else r.selectReceiverShader(Renderer::ActorMode::Baked, false);
    r.setZombieInstanceUniforms(shadow);
    GLint previous = 0;
    glGetIntegerv(GL_DRAW_INDIRECT_BUFFER_BINDING, &previous);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, buffers_[Commands]);
    for (std::size_t i=0; i<batches_.size(); ++i) {
        const auto& batch = batches_[i];
        const auto& asset = r.zombieBatches_[i];
        if (shadow) {
            glActiveTexture(GL_TEXTURE5);
            glBindTexture(GL_TEXTURE_BUFFER, asset.woundTexture);
            glActiveTexture(GL_TEXTURE0);
        }
        const GLuint firstList = shadow ? lists-1 : 0, endList = shadow ? lists : lists-1;
        for (GLuint list=firstList; list<endList; ++list) {
            const auto level = std::min(list, 3u);
            const auto& geometry = level ? asset.lods[level-1] : static_cast<const Renderer::ZombieGeometry&>(asset);
            const GLuint first = batch.commands[list];
            // RenderOnly submits even zero-instance commands. The CPU learns
            // the actual counts from readCounts() after the final GPU drain.
            const auto count = commands_[first].instances;
            if (mode_ != Mode::RenderOnly && !count) continue;
            auto& stats = r.zombieRenderStats_;
            if (shadow) stats.shadowLevels[level] += count;
            else {
                stats.cameraLevels[level] += count;
                r.zombieVisibleCount_ += count;
            }
            glUniform1i(r.animationCountLocation_, geometry.frameCount);
            glUniform1i(r.zombieCullBackfacesLocation_, GL_FALSE);
            GLint triangles = 0;
            for (std::size_t p=0; p<geometry.model.meshes.size(); ++p) {
                const auto& mesh = geometry.model.meshes[p];
                glUniform1i(r.zombieTriangleOffsetLocation_, triangles);
                r.applyMaterial(geometry.model, mesh.material, false);
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_BUFFER, geometry.animationTextures[p]);
                glActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_BUFFER, asset.palettes->texture());
                glActiveTexture(GL_TEXTURE0);
                const auto layout = geometry.animationLayouts[p];
                glUniform3i(r.animationLayoutLocation_, layout.x, layout.y, layout.z);
                glUniform1i(r.skinningLocation_, geometry.skinningEnabled[p]);
                glUniform1i(r.skinningBoneCountLocation_, geometry.skinningBoneCount);
                glBindVertexArray(mesh.vao);
                Renderer::bindZombieInstances(buffers_[Instances], 0);
                const auto offset = ((frame_-1)*commands_.size() + first + p) * sizeof(Command);
                glDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, reinterpret_cast<const void*>(offset));
                Renderer::bindZombieInstances(geometry.instanceBuffer, 0);
                triangles += mesh.count / 3;
                if (!shadow) ++r.zombieDrawCalls_;
            }
            (shadow ? stats.shadowTriangles : stats.cameraTriangles) += std::size_t(count)*triangles;
        }
    }
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, GLuint(previous));
}

std::vector<ZombieGpuCrowd::Counts> ZombieGpuCrowd::readCounts() const {
    std::vector<Command> history(frame_ * commands_.size());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffers_[Commands]);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, GLsizeiptr(history.size() * sizeof(Command)), history.data());
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
    std::vector<Counts> result(frame_);
    for (std::size_t f=0; f<frame_; ++f) {
        const auto* draws = history.data() + f * commands_.size();
        for (const auto& batch : batches_) {
            for (GLuint list=0; list<lists; ++list) {
                const auto count = draws[batch.commands[list]].instances;
                if (list == 4) result[f].shadow[3] += count;
                else result[f].camera[list] += count;
                for (auto i=batch.commands[list]; i<batch.commands[list+1]; ++i) {
                    const auto& draw = draws[i];
                    if (draw.instances != count || count > batch.count || draw.indices != commands_[i].indices ||
                        draw.firstInstance != commands_[i].firstInstance || draw.baseVertex || draw.firstIndex)
                        throw std::runtime_error("Invalid GPU crowd indirect command");
                    if (list != 4 && count) {
                        ++result[f].draws;
                        result[f].triangles += std::size_t(count) * (draw.indices/3);
                    }
                }
            }
        }
    }
    return result;
}
} // namespace viewer
