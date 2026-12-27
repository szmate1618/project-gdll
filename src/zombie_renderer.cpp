#include "renderer.hpp"
#include "zombie_instance_stream.hpp"
#include "zombie_gpu_crowd.hpp"
#include "visibility_buffer.hpp"
#include "frame_stage_profile.hpp"
#include "collision_world.hpp"
#include "zombie_animation.hpp"
#include "zombie_animation_blend.hpp"
#include "zombie_animation_buffer.hpp"
#include "zombie_animation_cache.hpp"
#include "zombie_lod.hpp"
#include "zombie_bounds.hpp"
#include "zombie_wound_surface.hpp"
#include "zombie_stains.hpp"
#include "zombie_gore_geometry.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cmath>
#include <cstddef>
#include <array>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <type_traits>

namespace viewer {
namespace {
struct SkinVertexGPU {
    std::array<std::uint32_t, 4> joints0{};
    std::array<float, 4> weights0{};
    std::array<std::uint32_t, 4> joints1{};
    std::array<float, 4> weights1{};
};

VisibilityBounds emptyBounds() {
    return {glm::vec3(std::numeric_limits<float>::max()),
            glm::vec3(std::numeric_limits<float>::lowest())};
}

void includeBounds(VisibilityBounds& bounds, const VisibilityBounds& other) {
    bounds.minimum = glm::min(bounds.minimum, other.minimum);
    bounds.maximum = glm::max(bounds.maximum, other.maximum);
}

VisibilityBounds transformedBounds(const VisibilityBounds& bounds, const glm::mat4& transform) {
    return transformedZombieBounds(bounds, transform);
}

// Shared idle time has already been reduced for this asset. The usual
// phase puts the sum in the first two cycles, so wrapping takes at most
// one subtraction. Preserve general phase handling at either extreme.
float idleFrame(float base, std::size_t frames, float phase) {
    const float count = static_cast<float>(frames);
    const float shifted = base + phase * count;
    if (shifted > 0 && shifted < count + count)
        return shifted >= count ? shifted - count : shifted;
    return animatedFrameFromBase(base, frames, phase);
}

double animationClock(const ZombieInstance& source, bool idle) {
    if (source.attackClip) return source.attackSeconds;
    return idle ? source.idleSeconds : source.walkSeconds;
}

// Truncation matches floor for nonnegative animation samples. Keep
// out-of-range values out of the integer conversion.
float wholeFrame(float value) {
    if (value >= 0.f && value < 0x1p31f) return static_cast<float>(static_cast<std::int32_t>(value));
    return std::floor(value);
}

bool canBlendAnimations(const AnimatedModel& asset) {
    if (asset.skeleton.empty() || asset.boneFrames.size() != asset.frameCount * asset.skeleton.size()) return false;
    for (int id = 1; id <= 4; ++id) {
        const auto* clip = zombieAnimationClipById(asset, id);
        if (clip && clip->boneFrames.size() != clip->frameCount * asset.skeleton.size()) return false;
    }
    for (std::size_t p = 0; p < asset.model.primitives.size(); ++p) {
        const auto& skin = asset.animation[p].skinning;
        if (skin.size() != asset.model.primitives[p].vertices.size()) return false;
        for (const auto& vertex : skin) {
            float weight = 0;
            for (const auto value : vertex.weights) weight += value;
            if (weight < .999f || weight > 1.001f) return false;
        }
    }
    return true;
}
}

Renderer::ZombieGPUInstance Renderer::zombieGPUInstance(const AnimatedModel& asset, const ZombieInstance& instance,
                                                       float boneBase) {
    const auto* clip = zombieAnimationClip(asset, instance);
    return {instance.transform, instance.phase,
            clip ? static_cast<float>(clip->firstFrame) : 0.0f,
            clip ? static_cast<float>(clip->frameCount) : 0.0f,
            0.0f,
            -1.0f, // Draw preparation assigns the pose after visibility selection.
            instance.hasPhysicalPose() ? 1.0f : 0.0f, 0.0f, boneBase, float(instance.bodyStains)};
}

void Renderer::uploadZombies(const ZombieLayer& zombies) {
    if (zombies.instances.empty()) return;
    if (animatedLocation_ < 0 || animationLocation_ < 0 || instancedLocation_ < 0 ||
        animationCountLocation_ < 0 || animationLayoutLocation_ < 0 ||
        skinningLocation_ < 0 || skinningBonesLocation_ < 0 || skinningBoneCountLocation_ < 0)
        throw std::runtime_error("Zombie rendering requires animation support in basic.vert");
    if (zombies.instances.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()))
        throw std::runtime_error("Too many zombie instances for an OpenGL draw");
    GLint maximumTexels = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maximumTexels);
    std::vector<std::vector<ZombieGPUInstance>> instances(zombies.assets.size());
    std::vector<std::vector<std::size_t>> sourceIndices(zombies.assets.size());
    for (std::size_t sourceIndex = 0; sourceIndex < zombies.instances.size(); ++sourceIndex) {
        const auto& instance = zombies.instances[sourceIndex];
        if (instance.asset >= instances.size()) throw std::runtime_error("Invalid zombie asset index");
        instances[instance.asset].push_back(zombieGPUInstance(zombies.assets[instance.asset], instance));
        sourceIndices[instance.asset].push_back(sourceIndex);
    }
    // Allocate ownership before creating any GPU resource, so partial failures
    // are covered by the renderer constructor's cleanup path.
    zombieBatches_.resize(zombies.assets.size());
    zombieVisibility_.reset(zombies.instances.size());
    zombieBatchLocals_.resize(zombies.instances.size());
    zombieBatchAssets_.resize(zombies.instances.size());
    zombieRenderStates_.resize(zombies.instances.size());
    zombieCount_ = zombies.instances.size();
    visibleZombies_.reserve(zombies.instances.size());
    displayedZombieSources_.reserve(zombies.instances.size());
    nextDisplayedZombieSources_.reserve(zombies.instances.size());
    for (std::size_t i = 0; i < zombies.assets.size(); ++i) {
        const auto& source = zombies.assets[i];
        auto& batch = zombieBatches_[i];
        batch.sourceIndices = std::move(sourceIndices[i]);
        for (std::size_t local = 0; local < batch.sourceIndices.size(); ++local) {
            zombieBatchLocals_[batch.sourceIndices[local]] = local;
            zombieBatchAssets_[batch.sourceIndices[local]] = i;
        }
        batch.staging = instances[i];
        if (source.frameCount < 2 || source.frameCount > static_cast<std::size_t>(std::numeric_limits<GLint>::max()) ||
            !std::isfinite(source.duration) || source.duration <= 0 ||
            source.animation.size() != source.model.primitives.size())
            throw std::runtime_error("Invalid baked zombie animation");
        batch.frameCount = static_cast<GLint>(source.frameCount);
        batch.count = static_cast<GLsizei>(instances[i].size());
        if (source.skeleton.size() > static_cast<std::size_t>(std::numeric_limits<GLint>::max()))
            throw std::runtime_error("Zombie skeleton has too many bones");
        batch.skinningBoneCount = static_cast<GLint>(source.skeleton.size());
        batch.canBlendAnimations = canBlendAnimations(source);
        if (i < zombies.lodAssets.size())
            for (const auto& lod : zombies.lodAssets[i])
                batch.canBlendAnimations = batch.canBlendAnimations && canBlendAnimations(lod);
        batch.woundSurfaces.push_back(prepareZombieWoundSurface(source));
        if (i < zombies.dismembermentAssets.size())
            for (const auto& mesh : zombies.dismembermentAssets[i].meshes)
                batch.woundSurfaces.push_back(prepareZombieWoundSurface(mesh));
        batch.closures.resize(batch.woundSurfaces.size());
        for (std::size_t variant=0; variant<batch.woundSurfaces.size(); ++variant) {
            const auto& asset = variant == 0 ? source : zombies.dismembermentAssets[i].meshes[variant-1];
            std::size_t count = batch.woundSurfaces[variant].closures.size();
            for (const auto& primitive : asset.model.primitives) count += primitive.indices.size()/3;
            batch.woundStride = std::max(batch.woundStride,count);
        }
        batch.woundLimit = std::min(std::size_t(maximumTexels), std::size_t(1 << 24));
        batch.animationBounds = emptyBounds();
        batch.bindBounds = emptyBounds();
        includeZombieGeometryBounds(source, batch.animationBounds, batch.bindBounds);
        // Fitted LODs can extend beyond the original mesh. Include every level
        // before publishing living bounds, and retain its bind extent for live poses.
        if (i < zombies.lodAssets.size())
            for (const auto& lod : zombies.lodAssets[i])
                includeZombieGeometryBounds(lod, batch.animationBounds, batch.bindBounds);
        // The GPU may round baked positions to FP16. Enclose both canonical
        // CPU poses and decoded GPU endpoints before publishing culling bounds.
        batch.animationBounds = zombieAnimationHalfBounds(batch.animationBounds);
        // Baked frames are scene-space meters; skinned bind vertices can still
        // be mesh-local centimeters. Keep these boxes separate. Live skinning
        // transforms the bind box through the palette before using it below.
        for (const auto& instance : batch.staging)
            batch.instanceBounds.push_back(transformedBounds(batch.animationBounds, instance.transform));
        batch.poseBounds.assign(batch.staging.size(), batch.animationBounds);
        batch.poseVersions.resize(batch.staging.size());
        batch.livePoses.resize(batch.staging.size());
        batch.removedPoses.resize(batch.staging.size());
        batch.palettes = std::make_unique<ZombiePaletteCache>(batch.staging.size(), source.skeleton.size(),
                                                              static_cast<std::size_t>(maximumTexels));
        uploadZombieGeometry(source, batch, batch.staging.size(), maximumTexels, &zombieTextures_);
        if (i < zombies.dismembermentAssets.size()) {
            const auto& prepared = zombies.dismembermentAssets[i].meshes;
            batch.severed.resize(prepared.size());
            for (std::size_t j = 0; j < prepared.size(); ++j) {
                uploadZombieGeometry(prepared[j], batch.severed[j], batch.staging.size(), maximumTexels, &zombieTextures_, true);
                for (const auto& primitive : prepared[j].model.primitives)
                    for (const auto& vertex : primitive.vertices) {
                        batch.bindBounds.minimum = glm::min(batch.bindBounds.minimum, vertex.position);
                        batch.bindBounds.maximum = glm::max(batch.bindBounds.maximum, vertex.position);
                    }
            }
        }
        if (i < zombies.lodAssets.size()) {
            if (zombies.lodAssets[i].size() > 3) throw std::runtime_error("At most three zombie LOD levels are supported");
            batch.lods.resize(zombies.lodAssets[i].size());
            for (std::size_t level = 0; level < batch.lods.size(); ++level)
                uploadZombieGeometry(zombies.lodAssets[i][level], batch.lods[level], batch.staging.size(), maximumTexels, &zombieTextures_);
        }
        // Closures are fixed shared geometry; only their wound mask changes at
        // runtime. Upload every variant before the owner releases CPU frames.
        for (std::size_t variant = 0; variant < batch.woundSurfaces.size(); ++variant) {
            const auto& surface = batch.woundSurfaces[variant];
            if (surface.closures.empty()) continue;
            const auto& asset = variant == 0 ? source : zombies.dismembermentAssets[i].meshes[variant - 1];
            uploadZombieGeometry(zombieWoundClosureModel(asset, surface), batch.closures[variant],
                                 batch.staging.size(), maximumTexels, &zombieTextures_);
        }
    }
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
    updateZombies(zombies);
    checkErrors("zombie upload");
}

void Renderer::bindZombieInstances(GLuint buffer, std::size_t byteOffset) {
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    const auto attribute = [byteOffset](GLuint index, GLint size, std::size_t field) {
        glVertexAttribPointer(index, size, GL_FLOAT, GL_FALSE, sizeof(ZombieGPUInstance),
                              reinterpret_cast<const void*>(byteOffset + field));
    };
    for (GLuint column = 0; column < 4; ++column)
        attribute(4 + column, 4, offsetof(ZombieGPUInstance, transform) + column * sizeof(glm::vec4));
    attribute(8, 4, offsetof(ZombieGPUInstance, phase));
    attribute(9, 1, offsetof(ZombieGPUInstance, animationFrame));
    attribute(10, 2, offsetof(ZombieGPUInstance, liveSkinning));
    attribute(11, 2, offsetof(ZombieGPUInstance, boneBase));
}

bool Renderer::setPersistentZombieInstances(bool enabled) {
    if (enabled && zombieGpuCrowd_) return false;
    if (enabled == bool(zombieStream_)) return true;
    if (enabled) {
        checkErrors("before zombie instance mapping");
        if (zombieRenderStates_.size() > std::numeric_limits<std::size_t>::max() / sizeof(ZombieGPUInstance)) return false;
        zombieStream_ = ZombieInstanceStream::create(zombieRenderStates_.size() * sizeof(ZombieGPUInstance));
        if (!zombieStream_) return false;
    } else zombieStream_.reset();
    // A replacement mapping has no valid records, even if the source layer is unchanged.
    for (auto& render : zombieRenderStates_) render.cameraSlot = -1;
    return true;
}

void Renderer::uploadZombieGeometry(const AnimatedModel& source, ZombieGeometry& geometry,
                                    std::size_t capacity, GLint maximumTexels, SharedTextures* shared, bool severed) {
    geometry.skinningBoneCount = static_cast<GLint>(source.skeleton.size());
    geometry.frameCount = static_cast<GLint>(source.frameCount);
    geometry.count = static_cast<GLsizei>(capacity);
    if (severed) uploadModel(shadedZombieCut(source.model), geometry.model, nullptr, shared);
    else uploadModel(source.model, geometry.model, nullptr, shared);
    // All variants share the same population. Let their CPU lists grow with
    // visibility so unused meshes cannot retain pages from animation decoding.
    // Both dog and zombie draws orphan the GL store before their first write.
    glGenBuffers(1, &geometry.instanceBuffer);
    geometry.animationBuffers.resize(geometry.model.meshes.size());
    geometry.animationTextures.resize(geometry.model.meshes.size());
    geometry.skinningBuffers.resize(geometry.model.meshes.size());
    geometry.skinningEnabled.resize(geometry.model.meshes.size());
    geometry.animationLayouts.resize(geometry.model.meshes.size());
    for (std::size_t p = 0; p < geometry.model.meshes.size(); ++p) {
        const auto& mesh = geometry.model.meshes[p];
        const auto& mat = material(geometry.model, mesh.material);
        if (mat.alphaMode == "BLEND")
            throw std::runtime_error("Instanced zombies require opaque or alpha-mask materials");
        const auto count = source.model.primitives[p].vertices.size();
        const auto& skinning = source.animation[p].skinning;
        const auto upload = zombieAnimationUpload(source, p, severed);
        const auto texelSize = upload.fullPrecision ? 16 : 8;
        if (upload.texels.size() / texelSize > static_cast<std::size_t>(maximumTexels))
            throw std::runtime_error("Zombie animation exceeds this GPU's texture buffer capacity");
        geometry.animationLayouts[p] = {static_cast<GLint>(count), static_cast<GLint>(upload.positionsPerFrame)};
        geometry.skinningEnabled[p] = skinning.empty() ? 0 : 1;
        glBindVertexArray(mesh.vao);
        bindZombieInstances(geometry.instanceBuffer, 0);
        for (GLuint index = 4; index <= 11; ++index) {
            glEnableVertexAttribArray(index);
            glVertexAttribDivisor(index, 1);
        }
        std::vector<SkinVertexGPU> skinVertices(count);
        if (!skinning.empty()) {
            if (skinning.size() != count) throw std::runtime_error("Zombie skinning data does not match vertices");
            for (std::size_t vertex = 0; vertex < count; ++vertex) {
                skinVertices[vertex].joints0 = {skinning[vertex].joints[0], skinning[vertex].joints[1],
                                                skinning[vertex].joints[2], skinning[vertex].joints[3]};
                // All 16 GL 3.3 attribute locations are in use. Store the
                // region in the high byte of the first packed joint index.
                const auto& skin = skinning[vertex];
                const auto dominant = std::max_element(skin.weights.begin(), skin.weights.end()) - skin.weights.begin();
                const auto region = zombieStainRegion(source, int(skin.joints[dominant]));
                skinVertices[vertex].joints0[0] |= region << 24;
                skinVertices[vertex].weights0 = {skinning[vertex].weights[0], skinning[vertex].weights[1],
                                                 skinning[vertex].weights[2], skinning[vertex].weights[3]};
                skinVertices[vertex].joints1 = {skinning[vertex].joints[4], skinning[vertex].joints[5],
                                                skinning[vertex].joints[6], skinning[vertex].joints[7]};
                skinVertices[vertex].weights1 = {skinning[vertex].weights[4], skinning[vertex].weights[5],
                                                 skinning[vertex].weights[6], skinning[vertex].weights[7]};
            }
        }
        if (upload.positionsPerFrame) {
            for (std::size_t v = 0; v < count; ++v) {
                auto& joint = skinVertices[v].joints0[1];
                joint = (joint & 0xffffu) | (std::uint32_t(upload.positionIndices[v]) << 16);
            }
        }
        glGenBuffers(1, &geometry.skinningBuffers[p]);
        glBindBuffer(GL_ARRAY_BUFFER, geometry.skinningBuffers[p]);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(skinVertices.size() * sizeof(SkinVertexGPU)),
                     skinVertices.data(), GL_STATIC_DRAW);
        glBindVertexArray(mesh.vao);
        glBindBuffer(GL_ARRAY_BUFFER, geometry.skinningBuffers[p]);
        glEnableVertexAttribArray(12);
        glVertexAttribIPointer(12, 4, GL_UNSIGNED_INT, sizeof(SkinVertexGPU),
                               reinterpret_cast<const void*>(offsetof(SkinVertexGPU, joints0)));
        glEnableVertexAttribArray(13);
        glVertexAttribPointer(13, 4, GL_FLOAT, GL_FALSE, sizeof(SkinVertexGPU),
                              reinterpret_cast<const void*>(offsetof(SkinVertexGPU, weights0)));
        glEnableVertexAttribArray(14);
        glVertexAttribIPointer(14, 4, GL_UNSIGNED_INT, sizeof(SkinVertexGPU),
                               reinterpret_cast<const void*>(offsetof(SkinVertexGPU, joints1)));
        glEnableVertexAttribArray(15);
        glVertexAttribPointer(15, 4, GL_FLOAT, GL_FALSE, sizeof(SkinVertexGPU),
                              reinterpret_cast<const void*>(offsetof(SkinVertexGPU, weights1)));
        glGenBuffers(1, &geometry.animationBuffers[p]);
        glBindBuffer(GL_TEXTURE_BUFFER, geometry.animationBuffers[p]);
        glBufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(upload.texels.size()),
                     upload.texels.data(), GL_STATIC_DRAW);
        const GLenum format = upload.fullPrecision ? GL_RGBA32F : GL_RGBA16F;
        glGenTextures(1, &geometry.animationTextures[p]);
        glBindTexture(GL_TEXTURE_BUFFER, geometry.animationTextures[p]);
        glTexBuffer(GL_TEXTURE_BUFFER, format, geometry.animationBuffers[p]);
    }
}

void Renderer::updateZombies(const ZombieLayer& zombies) {
    if (zombieBatches_.size() != zombies.assets.size())
        throw std::runtime_error("Zombie layer changed after renderer upload");
    if (zombieBatchLocals_.size() != zombies.instances.size())
        throw std::runtime_error("Zombie population changed after renderer upload");
    for (std::size_t asset = 0; asset < zombieBatches_.size(); ++asset)
        if (zombies.assets[asset].skeleton.size() != static_cast<std::size_t>(zombieBatches_[asset].skinningBoneCount))
            throw std::runtime_error("Zombie skeleton changed after renderer upload");
    const auto& changes = zombies.renderUpdates();
    const auto update = changes.since(zombieUpdateRevision_);
    const bool full = zombieSource_ != &zombies || update.full;
    zombieSource_ = &zombies;
    zombieUpdateStats_ = {};
    zombieUpdateStats_.full = full;
    if (full) {
        for (std::size_t asset = 0; asset < zombies.assets.size(); ++asset) {
            const auto& source = zombies.assets[asset];
            auto& timings = zombieBatches_[asset].clipTimings;
            timings[0] = {source.duration, source.frameCount};
            timings[1] = source.walkClip ? ZombieClipTiming{source.walkClip->duration, source.walkClip->frameCount} : timings[0];
            timings[2] = source.runClip ? ZombieClipTiming{source.runClip->duration, source.runClip->frameCount} : timings[0];
            timings[3] = source.attackLeftClip ? ZombieClipTiming{source.attackLeftClip->duration, source.attackLeftClip->frameCount} : timings[0];
            timings[4] = source.attackRightClip ? ZombieClipTiming{source.attackRightClip->duration, source.attackRightClip->frameCount} : timings[0];
        }
        for (std::size_t id = 0; id < zombies.instances.size(); ++id)
            updateZombieInstance(id, true, true);
    } else if (update.ids) {
        const auto& ids = *update.ids;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto id = ids[i];
            const bool moving = changes.transformOnly(id);
#if defined(__GNUC__) || defined(__clang__)
            // Source IDs are usually consecutive, but writes fan out across
            // the models' staging and bounds arrays. Prefetch those destinations.
            constexpr std::size_t ahead = 12;
            if (moving && i + ahead < ids.size()) {
                const auto& next = zombieRenderStates_[ids[i + ahead]];
                auto& batch = zombieBatches_[next.asset];
                __builtin_prefetch(&batch.staging[next.local], 1);
                __builtin_prefetch(&batch.instanceBounds[next.local], 1);
            }
#endif
            if (!moving && !changes.clockOnly(id)) {
                updateZombieInstance(id, changes.boundsChanged(id), false);
                continue;
            }
            // Both paths retain the clip, appearance and local pose bounds.
            // Selection still samples the latest time during a crossfade.
            auto& render = zombieRenderStates_[id];
            const auto& source = zombies.instances[id];
            render.animationSeconds = animationClock(source, render.clip == ZombieRenderClip::Idle);
            render.displayedFrame = -1;
            ++zombieUpdateStats_.instances;
            if (moving) {
                if (source.asset != render.asset) throw std::runtime_error("Zombie asset changed after renderer upload");
                auto& batch = zombieBatches_[render.asset];
                batch.staging[render.local].transform = source.transform;
                render.cameraSlot = -1;
                updateZombieWorldBounds(id, render, batch);
                ++zombieUpdateStats_.transformOnly;
            } else ++zombieUpdateStats_.clockOnly;
        }
    }
    // Publishing the cursor and retiring the batch happen only after all
    // instances succeed. Other consumers that missed it refresh conservatively.
    if (zombieGpuCrowd_) zombieGpuCrowd_->changed(full, update.ids);
    zombieUpdateRevision_ = update.revision;
    changes.acknowledge(update.revision);
}

void Renderer::updateZombieInstance(std::size_t id, bool boundsChanged, bool full) {
    if (id >= zombieBatchLocals_.size()) throw std::runtime_error("Invalid zombie source index");
    const auto asset = zombieBatchAssets_[id];
    auto& batch = zombieBatches_[asset];
    const auto local = zombieBatchLocals_[id];
    const auto& source = zombieSource_->instances[id];
    if (source.asset != asset) throw std::runtime_error("Zombie asset changed after renderer upload");
    auto& render = zombieRenderStates_[id];
    beginZombiePoseTransition(id, full);
    render.asset = asset;
    render.local = local;
    render.displayedFrame = -1;
    render.cameraSlot = -1;
    render.severedJoint = source.severedJoint;
    render.ragdoll = source.hasPhysicalPose();
    if (!source.activeRagdoll) displayedZombieAttacks_.erase(id);
    const auto& model = zombieSource_->assets[asset];
    render.clip = static_cast<ZombieRenderClip>(zombieAnimationClipId(model, source));
    render.animationSeconds = animationClock(source, render.clip == ZombieRenderClip::Idle);
    ++zombieUpdateStats_.instances;
    if (source.removed) {
        updateZombieWound(id, batch, batch.staging[local]);
        if (!batch.removedPoses[local]) --zombieCount_;
        batch.removedPoses[local] = true;
        zombieVisibility_.erase(id);
        batch.palettes->release(local);
        return;
    }
    if (batch.removedPoses[local]) ++zombieCount_;
    batch.removedPoses[local] = false;
    const bool live = source.hasPhysicalPose();
    if (full || (!live && !zombiePoseTransitions_.count(id))) batch.palettes->release(local);
    if (live && source.ragdollBones.size() != static_cast<std::size_t>(batch.skinningBoneCount))
        throw std::runtime_error("Live skeleton data does not match zombie asset");
    batch.staging[local] = zombieGPUInstance(zombieSource_->assets[asset], source);
    updateZombieWound(id, batch, batch.staging[local]);
    render.wounded = batch.staging[local].woundBase > 0;
    const bool poseChanged = full || live != batch.livePoses[local] ||
        (live && source.ragdollPoseVersion != batch.poseVersions[local]);
    if (poseChanged) {
        auto bounds = batch.animationBounds;
        if (live)
            for (const auto& bone : source.ragdollBones)
                includeBounds(bounds, transformedBounds(batch.bindBounds, bone));
        batch.poseBounds[local] = bounds;
        batch.poseVersions[local] = source.ragdollPoseVersion;
        batch.livePoses[local] = live;
    }
    if (boundsChanged || poseChanged || !zombieVisibility_.contains(id))
        updateZombieWorldBounds(id, render, batch);
}

void Renderer::updateZombieWorldBounds(std::size_t id, ZombieRenderState& render, ZombieBatch& batch) {
    ++zombieUpdateStats_.bounds;
    const auto local = render.local;
    const auto& transform = batch.staging[local].transform;
    const auto bounds = transformedBounds(batch.poseBounds[local], transform);
    auto& previous = batch.instanceBounds[local];
    const bool changed = bounds.minimum != previous.minimum || bounds.maximum != previous.maximum;
    previous = bounds;
    render.center = (bounds.minimum + bounds.maximum) * .5f;
    const auto root = glm::vec3(transform[3]);
    const auto extent = glm::max(glm::abs(bounds.minimum - root), glm::abs(bounds.maximum - root));
    zombieEyesightPadding_ = std::max({zombieEyesightPadding_, extent.x, extent.y, extent.z});
    if (changed || !zombieVisibility_.contains(id)) zombieVisibility_.update(id, previous);
}

Renderer::ZombieGPUInstance& Renderer::ZombieGeometry::cameraRecord(
        ZombieRenderState& render, std::size_t level, bool early, const ZombieGPUInstance& staged, bool reusable) {
    // Only the previous owner with unchanged staging and no live pose can
    // keep the record. The current frame still chooses the list and order.
    const auto list = static_cast<std::uint8_t>(2 * level + early);
    auto& records = early ? earlyCameraInstances : cameraInstances;
    const auto slot = early ? earlyCameraCount++ : cameraCount++;
    const bool same = reusable && render.cameraSlot == slot && render.cameraHistory.list == list;
    if (!early && mappedCamera) {
        // Each segment last held a different frame. Only reuse a physical slot
        // after this actor has initialized it since its last source/list change.
        static_assert(std::is_trivially_destructible_v<ZombieGPUInstance>);
        auto* address = mappedCamera + std::size_t(slot) * sizeof(ZombieGPUInstance);
        if (same && (render.cameraHistory.mappedFrames & mappedFrameBit))
            return *reinterpret_cast<ZombieGPUInstance*>(address);
        if (!same) render.cameraHistory.mappedFrames = 0;
        render.cameraHistory.mappedFrames |= mappedFrameBit;
        render.cameraHistory.list = list;
        render.cameraSlot = reusable ? slot : -1;
        return *new (address) ZombieGPUInstance(staged);
    }
    if (std::size_t(slot) == records.size()) records.push_back(staged);
    else if (same) return records[slot];
    else records[slot] = staged;
    render.cameraSlot = reusable ? slot : -1;
    render.cameraHistory = {list, 0};
    return records[slot];
}

void Renderer::prepareZombieDraws(const Frustum& cameraFrustum, const Frustum* lightFrustum,
                                  const Camera& camera, const glm::mat4& projection, double seconds, const Frustum* flashlightFrustum) {
    zombiePaletteStats_ = {};
    zombieRenderStats_ = {};
    zombieVisibilityStats_ = {};
    zombieDrawCalls_ = zombieVisibleCount_ = 0;
    hasEarlyCrowd_ = false;
    earlyCrowdCoverage_ = 0.f;
    earlyCrowdStained_ = false;
    if (!zombieSource_) return;
    if (!std::isfinite(seconds) || seconds < 0) seconds = 0;
    // Keep the last published camera pose until a new frame replaces it, even
    // when owning simulation updates occur between input and rendering.
    nextDisplayedZombieSources_.clear();
    bool interrupted = false;
    const auto resetLists = [&](ZombieGeometry& geometry) {
        if (geometry.cameraCount || geometry.earlyCameraCount) interrupted = true;
        geometry.cameraCount = geometry.earlyCameraCount = 0;
        geometry.mappedCamera = nullptr;
        geometry.woundedCameraInstances.clear();
        geometry.shadowInstances.clear();
        geometry.flashlightInstances.clear();
    };
    for (auto& batch : zombieBatches_) {
        const auto& idle = batch.clipTimings[static_cast<std::size_t>(ZombieRenderClip::Idle)];
        batch.idleFrameBase = animatedFrameBase(idle.duration, idle.frameCount, seconds);
        resetLists(batch);
        for (auto& lod : batch.lods) resetLists(lod);
        for (auto& mesh : batch.severed) {
            mesh.cameraInstances.clear(); mesh.woundedCameraInstances.clear();
            mesh.shadowInstances.clear(); mesh.flashlightInstances.clear();
        }
        batch.palettes->beginFrame();
    }
    // A failed preparation may have overwritten slots without retiring their owners.
    if (interrupted)
        for (auto& render : zombieRenderStates_) render.cameraSlot = -1;
    prepareZombiePoseTransitions(seconds);
    if (zombieGpuCrowd_) {
        if (flashlightFrustum) throw std::logic_error("GPU crowd trial does not support flashlight shadows");
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::zombieSelection);
        zombieGpuCrowd_->prepare(cameraFrustum, zombieShadows_ ? lightFrustum : nullptr,
                                 camera.position(), projection[1][1]);
        return;
    }
    {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::zombieQuery);
        std::optional<VisibilityBounds> cameraRegion;
        auto radius = zombieCameraDrawRadius(projection[1][1], zombieDistanceDetail_, zombieDrawDistance_);
        if (playerAttributes_) {
            const float sightRadius = actorEyesight_.invisibleDistance;
            radius = (radius ? std::min(*radius, sightRadius) : sightRadius) + zombieEyesightPadding_;
        }
        if (radius) {
            const auto eye = camera.position();
            // Include coordinate-rounding error as well as policy rounding.
            const float padding = 8 * std::numeric_limits<float>::epsilon() *
                std::max({1.f, std::abs(eye.x), std::abs(eye.y), std::abs(eye.z)});
            const glm::vec3 extent(*radius + padding);
            cameraRegion = VisibilityBounds{eye - extent, eye + extent};
        }
        zombieVisibilityStats_ = zombieVisibility_.query(cameraFrustum, zombieShadows_ ? lightFrustum : nullptr,
            zombieCulling_, visibleZombies_, zombieShadows_ ? flashlightFrustum : nullptr,
            cameraRegion ? &*cameraRegion : nullptr, camera.position());
    }
    if (zombieStream_ && !visibleZombies_.empty()) {
        // Let the GPU finish the previous use while the CPU queries visibility.
        // Fixed per-asset capacity keeps slot addresses stable as the view changes.
        auto* mapped = zombieStream_->beginFrame();
        for (auto& batch : zombieBatches_) {
            auto& far = batch.lods.empty() ? static_cast<ZombieGeometry&>(batch) : batch.lods.back();
            far.mappedCamera = mapped;
            far.mappedFrameBit = zombieStream_->frameBit();
            mapped += batch.staging.size() * sizeof(ZombieGPUInstance);
        }
    }
    {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::zombieSelection);
        for (std::size_t i = 0; i < visibleZombies_.size(); ++i) {
            const auto& visible = visibleZombies_[i];
#if defined(__GNUC__) || defined(__clang__)
            // The displayed pose lives inside a large gameplay record.
            // Fetch it while processing earlier actors in the sorted list.
            constexpr std::size_t ahead = 20;
            if (i + ahead < visibleZombies_.size()) {
                const auto& next = visibleZombies_[i + ahead];
                if (next.camera) __builtin_prefetch(&zombieSource_->instances[next.instance].displayedAnimationFrame);
            }
#endif
            auto& render = zombieRenderStates_[visible.instance];
            auto& batch = zombieBatches_[render.asset];
            const auto local = render.local;
            const auto& staged = batch.staging[local];
            if (forestViewRange_ && !forestViewRange_->intersects(batch.instanceBounds[local])) continue;
            const float distance = glm::length(render.center - camera.position());
            const auto detail = zombieCameraDetail(distance, projection[1][1], zombieDistanceDetail_,
                playerAttributes_ ? 0.f : zombieDrawDistance_);
            bool cameraVisible = visible.camera && detail.visible;
            if (playerAttributes_) {
                const auto rootOffset = glm::vec3(staged.transform[3]) - camera.position();
                float limit = actorEyesight_.invisibleDistance;
                if (zombieDistanceDetail_ && zombieDrawDistance_ > 0)
                    limit = std::min(limit, zombieDrawDistance_ * eyesightMagnification(projection[1][1]));
                cameraVisible = cameraVisible && glm::dot(rootOffset, rootOffset) < limit * limit;
            }
            if (visible.camera && !cameraVisible) ++zombieRenderStats_.distanceCulled;
            const bool shadowVisible = visible.shadow && zombieShadows_;
            const bool flashlightVisible = visible.flashlight && zombieShadows_;
            if (!cameraVisible && !shadowVisible && !flashlightVisible) continue;
            const auto transition = zombiePoseTransitions_.find(visible.instance);
            const bool blending = transition != zombiePoseTransitions_.end();
            // Wound masks address original vertices. Keep them on the base mesh.
            const auto cameraLevel = render.wounded ? 0 : std::min(
                std::max(detail.level, skipHighestDetail_ ? std::size_t(1) : std::size_t(0)), batch.lods.size());
            auto& cameraGeometry = cameraLevel ? batch.lods[cameraLevel - 1] : static_cast<ZombieGeometry&>(batch);
            const bool ordinary = cameraVisible && !render.wounded && render.severedJoint < 0;
            // Leave a small margin at the shader's root-based opacity boundary.
            const bool early = ordinary &&
                (sceneStats_.surfaces.active || (earlyCrowd_ && playerAttributes_)) &&
                (!playerAttributes_ || glm::distance(glm::vec3(staged.transform[3]), camera.position()) <
                    actorEyesight_.opaqueDistance - .01f);
            ZombieGPUInstance temporary;
            auto& instance = ordinary
                ? cameraGeometry.cameraRecord(render, cameraLevel, early, staged, !render.ragdoll && !blending)
                : temporary;
            if (!ordinary) {
                render.cameraSlot = -1;
                instance = staged;
            }
            if (render.ragdoll && batch.skinningBoneCount > 0) {
                const auto& source = zombieSource_->instances[visible.instance];
                instance.boneBase = batch.palettes->request(local, source.ragdollPoseVersion, source.ragdollBones);
            } else if (blending) {
                instance.liveSkinning = 1;
                instance.boneBase = batch.palettes->request(local, transition->second.revision, transition->second.palette);
            }
            const auto& timing = batch.clipTimings[static_cast<std::size_t>(render.clip)];
            const float duration = timing.duration;
            const auto frames = timing.frameCount;
            const bool attack = render.clip == ZombieRenderClip::AttackLeft || render.clip == ZombieRenderClip::AttackRight;
            const float frame = !render.ragdoll && render.clip == ZombieRenderClip::Idle && render.animationSeconds < 0
                ? idleFrame(batch.idleFrameBase, frames, instance.phase)
                : zombieRenderAnimationFrame(visible.instance);
            if (render.severedJoint >= 0) {
                if (!render.ragdoll || std::size_t(render.severedJoint) >= batch.severed.size())
                    throw std::runtime_error("Invalid severed zombie geometry");
                auto& mesh = batch.severed[std::size_t(render.severedJoint)];
                instance.animationFrame = 0;
                if (cameraVisible) { mesh.woundedCameraInstances.push_back(instance); ++zombieRenderStats_.cameraLevels[0]; }
                if (shadowVisible) { mesh.shadowInstances.push_back(instance); ++zombieRenderStats_.shadowLevels[0]; }
                if (flashlightVisible) { mesh.flashlightInstances.push_back(instance); ++zombieRenderStats_.flashlightLevels[0]; }
                continue;
            }
            if (cameraVisible) {
                float displayedFrame = frame;
                const bool stepped = detail.animationHz > 0 && !render.ragdoll && !attack && !blending;
                if (stepped) {
                    // Snap to authored baked frames on a lower-rate cycle grid. Both
                    // GPU and hit tests use this same published pose.
                    const auto samples = std::max(1.0f, wholeFrame(duration * detail.animationHz));
                    const auto bucket = wholeFrame(frame / static_cast<float>(frames) * samples);
                    displayedFrame = wholeFrame(bucket / samples * static_cast<float>(frames));
                }
                if (instance.animationFrame != displayedFrame) instance.animationFrame = displayedFrame;
                if (instance.animationStep != float(stepped)) instance.animationStep = float(stepped);
                nextDisplayedZombieSources_.push_back(visible.instance);
                render.displayedFrame = displayedFrame;
                render.displayedDistance = distance;
                const auto& source = zombieSource_->instances[visible.instance];
                if (blending || source.displayedAnimationBlend)
                    zombieSource_->publishAnimationBlend(visible.instance, blending ? transition->second.blend : nullptr);
                if (render.ragdoll && source.activeRagdoll) {
                    auto& displayed = displayedZombieAttacks_[visible.instance];
                    displayed.transform = instance.transform;
                    displayed.root = source.restRoot;
                    displayed.bones = source.ragdollBones;
                }
                const auto clip = static_cast<int>(render.clip);
                // Another renderer can publish a different pose into this layer.
                // Compare authoritative fields rather than a private last value.
                if (source.displayedAnimationFrame != displayedFrame || source.displayedAnimationClip != clip) {
                    source.displayedAnimationFrame = displayedFrame;
                    source.displayedAnimationClip = clip;
                    ++zombieRenderStats_.posePublications;
                }
                if (render.wounded) cameraGeometry.woundedCameraInstances.push_back(instance);
                else if (early) {
                    // Project roughly one square metre per opaque actor. Overlap
                    // counts twice, so use this only to select rendering work.
                    if (earlyCrowdCoverage_ < 1.f)
                        earlyCrowdCoverage_ += .25f * projection[0][0] * projection[1][1] /
                                               std::max(.01f, distance * distance);
                    hasEarlyCrowd_ = true;
                    earlyCrowdStained_ |= instance.bodyStains != 0;
                }
                ++zombieRenderStats_.cameraLevels[cameraLevel];
            } else {
                // Both shadow passes share the displayed pose if there is one.
                instance.animationFrame = std::floor(frame);
                instance.animationStep = 1;
            }
            if (shadowVisible) {
                // Lowest mesh is adequate for the limited-resolution sun map.
                const auto level = zombieDistanceDetail_ ? batch.lods.size() :
                    std::min(skipHighestDetail_ ? std::size_t(1) : std::size_t(0), batch.lods.size());
                auto& geometry = level ? batch.lods[level - 1] : static_cast<ZombieGeometry&>(batch);
                geometry.shadowInstances.push_back(instance);
                ++zombieRenderStats_.shadowLevels[level];
            }
            if (flashlightVisible) {
                // Nearby flashlight silhouettes need more detail than sun shadows.
                const auto level = (zombieDistanceDetail_ && distance >= 12) || skipHighestDetail_ ?
                    std::min(std::size_t(1), batch.lods.size()) : 0;
                auto& geometry = level ? batch.lods[level - 1] : static_cast<ZombieGeometry&>(batch);
                geometry.flashlightInstances.push_back(instance);
                ++zombieRenderStats_.flashlightLevels[level];
            }
        }
        const auto finishLists = [](ZombieGeometry& geometry) {
            geometry.mappedCount = geometry.mappedCamera ? geometry.cameraCount : 0;
            geometry.cameraInstances.resize(geometry.mappedCamera ? 0 : geometry.cameraCount);
            geometry.earlyCameraInstances.resize(geometry.earlyCameraCount);
            geometry.cameraCount = geometry.earlyCameraCount = 0;
        };
        for (auto& batch : zombieBatches_) {
            finishLists(batch);
            for (auto& lod : batch.lods) finishLists(lod);
        }
        // Only actors that left this renderer's camera list need retirement.
        // Visibility already returns unique ascending source IDs, so merge the
        // two retained lists without another sort or a population-wide clear.
        if (nextDisplayedZombieSources_ != displayedZombieSources_) {
            auto current = nextDisplayedZombieSources_.begin();
            for (const auto id : displayedZombieSources_) {
                while (current != nextDisplayedZombieSources_.end() && *current < id) ++current;
                if (current != nextDisplayedZombieSources_.end() && *current == id) continue;
                zombieRenderStates_[id].displayedFrame = -1;
                zombieRenderStates_[id].cameraSlot = -1;
                displayedZombieAttacks_.erase(id);
                const auto& source = zombieSource_->instances[id];
                if (source.displayedAnimationBlend) zombieSource_->publishAnimationBlend(id, nullptr);
                if (source.displayedAnimationFrame != -1) {
                    source.displayedAnimationFrame = -1;
                    ++zombieRenderStats_.poseRetirements;
                }
            }
        }
        displayedZombieSources_.swap(nextDisplayedZombieSources_);
    }
    {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::zombiePalettes);
        for (auto& batch : zombieBatches_) {
            batch.palettes->flush();
            const auto& stats = batch.palettes->stats();
            zombiePaletteStats_.needed += stats.needed;
            zombiePaletteStats_.uploaded += stats.uploaded;
            zombiePaletteStats_.uploadCalls += stats.uploadCalls;
            zombiePaletteStats_.uploadBytes += stats.uploadBytes;
            zombiePaletteStats_.resident += stats.resident;
            zombiePaletteStats_.storageBytes += stats.storageBytes;
        }
    }
    {
        frame_stage_profile::Timer timer(frame_stage_profile::Stage::zombieErrorCheck);
        checkErrors("zombie palette update");
    }
}

std::optional<ZombieShotTrace> Renderer::traceZombieShot(glm::vec3 origin, glm::vec3 direction,
                                                       const CollisionWorld& world) {
    if (!zombieSource_) return std::nullopt;
    for (int axis = 0; axis < 3; ++axis)
        if (!std::isfinite(origin[axis]) || !std::isfinite(direction[axis])) return std::nullopt;
    const double length = glm::length(glm::dvec3(direction));
    if (length < 1e-12) return std::nullopt;
    direction = glm::vec3(glm::dvec3(direction) / length);
    zombieVisibility_.queryRay(origin, direction, zombieShotCandidates_);
    std::optional<ZombieShotTrace> nearest;
    for (const auto id : zombieShotCandidates_) {
        const auto& render = zombieRenderStates_[id];
        if (render.displayedFrame < 0) continue;
        const auto physical = displayedZombieAttacks_.find(id);
        if (render.ragdoll && physical == displayedZombieAttacks_.end()) continue;
        const auto& batch = zombieBatches_[render.asset];
        const auto& cached = batch.staging[render.local];
        const auto& source = zombieSource_->instances[id];
        const auto currentModel = glm::dmat4(source.restTransform);
        if (!std::isfinite(glm::determinant(currentModel)) || glm::determinant(currentModel) == 0) continue;
        ZombieInstance displayed;
        displayed.asset = render.asset;
        displayed.transform = displayed.restTransform = cached.transform;
        // Fixed affine asset normalization cancels here. Preserve its scale,
        // shear and reflection while recovering the old rigid gameplay root.
        displayed.restRoot = glm::mat4(glm::dmat4(cached.transform) * glm::inverse(currentModel) *
                                      glm::dmat4(source.restRoot));
        displayed.displayedAnimationFrame = render.displayedFrame;
        displayed.displayedAnimationClip = static_cast<int>(render.clip);
        const auto transition = zombiePoseTransitions_.find(id);
        if (transition != zombiePoseTransitions_.end()) displayed.displayedAnimationBlend = transition->second.blend;
        displayed.walking = render.clip == ZombieRenderClip::Walk || render.clip == ZombieRenderClip::Run;
        displayed.running = render.clip == ZombieRenderClip::Run;
        displayed.attackClip = render.clip == ZombieRenderClip::AttackLeft ? 1 : render.clip == ZombieRenderClip::AttackRight ? 2 : 0;
        if (physical != displayedZombieAttacks_.end()) {
            displayed.activeRagdoll = true;
            displayed.transform = displayed.restTransform = physical->second.transform;
            displayed.restRoot = physical->second.root;
            displayed.ragdollBones = physical->second.bones;
        }
        const auto& timing = zombieBatches_[render.asset].clipTimings[static_cast<std::size_t>(render.clip)];
        const auto intervals = timing.frameCount - (displayed.attackClip && timing.frameCount ? 1 : 0);
        const double seconds = intervals ? double(render.displayedFrame) * timing.duration / intervals : 0;
        displayed.attackSeconds = displayed.walkSeconds = displayed.idleSeconds = seconds;
        const ZombieWound* displayedWound = nullptr;
        if (cached.woundBase > 0) {
            const auto row = batch.woundRows.find(id);
            if (row == batch.woundRows.end()) continue;
            displayedWound = &row->second.displayedWound;
        }
        const auto hit = zombieSource_->traceShot(id, displayed, origin, direction, seconds, displayedWound);
        if (hit && (!nearest || hit->distance < nearest->distance)) nearest = hit;
    }
    if (nearest) {
        const auto point = origin + direction * nearest->distance;
        if (!world.clearShot(origin,point)) return std::nullopt;
    }
    return nearest;
}

std::size_t Renderer::ZombieGeometry::prepareEarlyRanges(EarlyRanges& ranges, bool haveStains) const {
    const auto count = static_cast<GLsizei>(earlyCameraInstances.size());
    if (!haveStains || !opaquePassCompatible) {
        ranges[0] = {count, opaquePassCompatible};
        return 1;
    }

    // Preserve instance order on exact depth ties. If stains are too
    // interleaved, fall back for this model and level of detail alone.
    std::size_t used = 0;
    for (GLsizei begin = 0; begin < count;) {
        if (used == ranges.size()) {
            ranges[0] = {count, false};
            return 1;
        }
        const bool clean = earlyCameraInstances[begin].bodyStains == 0;
        GLsizei end = begin + 1;
        while (end < count && (earlyCameraInstances[end].bodyStains == 0) == clean) ++end;
        ranges[used++] = {end, clean};
        begin = end;
    }
    return used;
}

namespace {
template<class Draw>
void biasedCrowdDepth(Draw draw) {
    // Bias away from the camera. The strict color test then restores the
    // original depth and the first actor still wins on coincident surfaces.
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(0, sceneReversedDepth ? -8.f : 8.f);
    draw();
    glDisable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(0, 0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}
}

void Renderer::warmCrowdDepth(const Camera& camera) {
    if (!earlyCrowd_ || !opaqueCrowd_ || opaqueCrowd_->visibility || zombieGpuCrowd_) return;
    // Waiting for three actors to surround the player left a first draw
    // stall per mesh. Submit one idle pose per close mesh during loading.
    // Only the depth lists are temporary. No simulated actor is moved.
    ZombieGPUInstance actor{};
    actor.transform = glm::translate(glm::mat4(1), camera.position() + 3.f * camera.direction() - glm::vec3(0, 1, 0));
    actor.boneBase = -1;
    const auto prepare = [&](ZombieGeometry& geometry) {
        geometry.depthInstances.clear();
        if (geometry.count && geometry.opaquePassCompatible) geometry.depthInstances.push_back(actor);
    };
    for (auto& batch : zombieBatches_) {
        prepare(batch);
        if (!batch.lods.empty()) prepare(batch.lods.front()); // Skip highest detail.
    }
    bindBasicProgram(opaqueCrowd_->program, opaqueCrowd_->uniforms);
    applyBasicSamplersAndVisibility();
    glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, glm::value_ptr(camera.view()));
    const auto projection = sceneProjection(camera, float(width_) / height_);
    glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, glm::value_ptr(projection));
    biasedCrowdDepth([&] { drawZombies(ZombiePass::CrowdDepth); });
    selectBasicShader();
}

void Renderer::drawCrowdDepth(const Camera& camera, const glm::mat4& projection) {
    if (earlyCrowdCoverage_ < .5f || camera.viewMode() != Camera::ViewMode::original) return;
    frame_stage_profile::Timer timer(frame_stage_profile::Stage::zombieDraws);
    const auto facing = camera.direction();
    std::size_t nearby = 0;
    const auto collect = [&](ZombieGeometry& geometry) {
        auto& depth = geometry.depthInstances;
        depth.clear();
        const auto& actors = geometry.earlyCameraInstances;
        if (!geometry.opaquePassCompatible || actors.empty()) return;
        // A stained batch can switch vertex programs during the color pass.
        // Use only batches that keep this exact opaque program throughout.
        if (earlyCrowdStained_ && std::any_of(actors.begin(), actors.end(),
                [](const auto& actor) { return actor.bodyStains != 0; })) return;
        for (const auto& actor : actors) {
            // Nearby bodies just outside the lens can still cover its edges.
            // This only selects extra depth work. Every actor still draws in color.
            const auto d = glm::vec3(actor.transform[3]) - camera.position();
            if (d.x*d.x + d.z*d.z > 1.85f*1.85f || std::abs(d.y) > 3.f) continue;
            const float forward = d.x*facing.x + d.z*facing.z;
            const float side = std::abs(d.z*facing.x - d.x*facing.z);
            if (forward >= 0 && side <= forward / projection[0][0] + .35f)
                depth.push_back(actor);
        }
        nearby += depth.size();
    };
    for (auto& batch : zombieBatches_) {
        collect(batch);
        for (auto& lod : batch.lods) collect(lod);
    }
    if (nearby >= 3) biasedCrowdDepth([&] { drawZombieGroup(ZombiePass::CrowdDepth, false); });
}

void Renderer::drawZombies(ZombiePass pass) {
    frame_stage_profile::Timer timer(frame_stage_profile::Stage::zombieDraws);
    const bool shadowPass = pass == ZombiePass::SunShadow || pass == ZombiePass::FlashlightShadow;
    if (zombieBatches_.empty()) return;
    if (zombieGpuCrowd_) {
        if (shadowPass || pass == ZombiePass::Camera) zombieGpuCrowd_->draw(shadowPass);
    } else {
        if (!shadowPass) drawZombieGroup(pass, false);
        if (shadowPass || pass == ZombiePass::Camera) drawZombieGroup(pass, true);
    }
    if (zombieStream_ && pass == ZombiePass::Camera) zombieStream_->endFrame();
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glUniform1i(animatedLocation_, GL_FALSE);
    glUniform1i(zombieCullBackfacesLocation_, GL_FALSE);
    glUniform1i(instancedLocation_, GL_FALSE);
    glFrontFace(GL_CCW);
}

void Renderer::setZombieInstanceUniforms(bool shadowPass) {
    glUniform1i(zombieSaturationRampLocation_, !shadowPass);
    glUniform1i(instancedLocation_, GL_TRUE);
    glUniform1i(animatedLocation_, GL_TRUE);
    glUniform1i(animationLocation_, 1);
    glUniform1i(skinningBonesLocation_, 2);
}

void Renderer::drawZombieGroup(ZombiePass pass, bool wounds) {
    const bool shadowPass = pass == ZombiePass::SunShadow || pass == ZombiePass::FlashlightShadow;
    const bool depth = pass == ZombiePass::CrowdDepth;
    const bool trial = depth || pass == ZombiePass::OpaqueCrowd || pass == ZombiePass::Surface;
    auto* capture = pass == ZombiePass::OpaqueCrowd ? opaqueCrowd_->visibility.get() : nullptr;
    const bool forward = pass == ZombiePass::OpaqueCrowd && !capture;
    if (shadowPass) selectBasicShader();
    else if (wounds) selectReceiverShader(ActorMode::Wounded, playerAttributes_.has_value());
    if (wounds || trial) setZombieInstanceUniforms(shadowPass);
    std::optional<ActorMode> bound;
    for (auto& batch : zombieBatches_) {
        // A single ragdoll or crossfade keeps the whole asset batch on the mixed path.
        // Preserve instance order, including for direct writes into a mapped buffer.
        const auto mode = batch.palettes->stats().needed ? ActorMode::Mixed : ActorMode::Baked;
        if (wounds) {
            glActiveTexture(GL_TEXTURE5);
            glBindTexture(GL_TEXTURE_BUFFER, batch.woundTexture);
            glActiveTexture(GL_TEXTURE0);
        }
        const auto surfaceLevels = 1+batch.lods.size()+batch.severed.size();
        const auto geometryLevels = wounds ? surfaceLevels+batch.closures.size() : 1+batch.lods.size();
        for (std::size_t level = 0; level < geometryLevels; ++level) {
            const bool closure = level >= surfaceLevels;
            if (closure && shadowPass) continue;
            const auto variant = closure ? level-surfaceLevels : 0;
            auto& geometry = closure ? batch.closures[variant] : level == 0 ? static_cast<ZombieGeometry&>(batch) :
                level <= batch.lods.size() ? batch.lods[level-1] : batch.severed[level-batch.lods.size()-1];
            if (geometry.count == 0) continue;
            if (closure) {
                const auto& exterior = variant == 0 ? static_cast<ZombieGeometry&>(batch) : batch.severed[variant-1];
                geometry.cameraInstances.clear();
                for (const auto& instance : exterior.woundedCameraInstances)
                    if (instance.woundBase > 0) geometry.cameraInstances.push_back(instance);
            }
            const auto& visible = depth ? geometry.depthInstances :
                pass == ZombiePass::FlashlightShadow ? geometry.flashlightInstances :
                shadowPass ? geometry.shadowInstances :
                (trial || pass == ZombiePass::EarlyCamera) ? geometry.earlyCameraInstances :
                wounds && !closure ? geometry.woundedCameraInstances : geometry.cameraInstances;
            const bool direct = geometry.mappedCamera && !wounds && pass == ZombiePass::Camera;
            const auto count = direct ? geometry.mappedCount : static_cast<GLsizei>(visible.size());
            if (!shadowPass && !closure && !depth) zombieVisibleCount_ += count;
            if (count == 0) continue;
            if (!wounds && !trial && bound != mode) {
                selectReceiverShader(mode, playerAttributes_.has_value());
                setZombieInstanceUniforms(false);
                bound = mode;
            }
            const bool torsoBackfaces = !shadowPass && wounds && std::any_of(visible.begin(),visible.end(),
                [](const auto& instance) { return instance.woundBase > 0; });
            ZombieGeometry::EarlyRanges plan;
            const auto ranges = forward ? geometry.prepareEarlyRanges(plan, earlyCrowdStained_) : 1;
            if (direct) zombieRenderStats_.mappedInstances += count;
            else glBindBuffer(GL_ARRAY_BUFFER, geometry.instanceBuffer);
            GLint triangleOffset = closure ? static_cast<GLint>(batch.woundSurfaces[variant].triangleCount) : 0;
            for (std::size_t p = 0; p < geometry.model.meshes.size(); ++p) {
                const auto& mesh = geometry.model.meshes[p];
                GLsizei begin = 0;
                for (std::size_t r = 0; r < ranges; ++r) {
                    const auto end = forward ? plan[r].end : count;
                    const auto length = end - begin;
                    const bool specialized = forward && plan[r].specialized;
                    if (forward && (specialized != (activeBasicProgram_ == opaqueCrowd_->program) ||
                                    (!specialized && bound != mode))) {
                        glUniform1i(animatedLocation_, GL_FALSE);
                        glUniform1i(instancedLocation_, GL_FALSE);
                        if (specialized)
                            bindBasicProgram(opaqueCrowd_->program, opaqueCrowd_->uniforms);
                        else {
                            selectReceiverShader(mode, true);
                            bound = mode;
                        }
                        setZombieInstanceUniforms(false);
                    }
                    // GL 3.3 draws start at instance zero. Stream a split range
                    // in mesh order, retaining the single upload for whole lists.
                    if (p == 0 || ranges > 1) {
                        if (!direct) {
                            const auto capacity = depth || ranges > 1 ? std::size_t(length) : batch.staging.size();
                            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(capacity * sizeof(ZombieGPUInstance)),
                                         nullptr, GL_STREAM_DRAW);
                            glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(length * sizeof(ZombieGPUInstance)),
                                            visible.data() + begin);
                        }
                        glUniform1i(animationCountLocation_, geometry.frameCount);
                    }
                    glUniform1i(zombieTriangleOffsetLocation_, triangleOffset);
                    applyMaterial(geometry.model, mesh.material, false);
                    glUniform1i(zombieCullBackfacesLocation_, torsoBackfaces && !material(geometry.model,mesh.material).doubleSided);
                    // Keep torso backs visible; the fragment shader preserves culling
                    // for every other triangle and for unwounded instances.
                    if (torsoBackfaces) glDisable(GL_CULL_FACE);
                    glActiveTexture(GL_TEXTURE1);
                    glBindTexture(GL_TEXTURE_BUFFER, geometry.animationTextures[p]);
                    glActiveTexture(GL_TEXTURE2);
                    glBindTexture(GL_TEXTURE_BUFFER, batch.palettes->texture());
                    glActiveTexture(GL_TEXTURE0);
                    const auto layout = geometry.animationLayouts[p];
                    glUniform2i(animationLayoutLocation_, layout.x, layout.y);
                    glUniform1i(skinningLocation_, geometry.skinningEnabled[p]);
                    glUniform1i(skinningBoneCountLocation_, geometry.skinningBoneCount);
                    glBindVertexArray(mesh.vao);
                    if (capture) capture->drawRange(mesh.count / 3, length);
                    if (direct)
                        bindZombieInstances(zombieStream_->bufferForDraw(), zombieStream_->offset(geometry.mappedCamera));
                    glDrawElementsInstanced(GL_TRIANGLES, mesh.count, GL_UNSIGNED_INT, nullptr, length);
                    // The VAO also serves shadow, wound and early camera lists.
                    if (direct) bindZombieInstances(geometry.instanceBuffer, 0);
                    if (specialized || capture)
                        sceneStats_.specializedCrowdTriangles += std::size_t(length) * (mesh.count / 3);
                    if (!shadowPass) ++zombieDrawCalls_;
                    begin = end;
                }
                triangleOffset += mesh.count/3;
                if (!shadowPass) {
                    zombieRenderStats_.cameraTriangles += std::size_t(count) * static_cast<std::size_t>(mesh.count / 3);
                    if (depth) zombieRenderStats_.depthTriangles += visible.size() * (mesh.count/3);
                    if (pass == ZombiePass::Surface) sceneStats_.surfaces.actorTriangles += visible.size() * (mesh.count/3);
                } else if (pass == ZombiePass::SunShadow) zombieRenderStats_.shadowTriangles += visible.size() * static_cast<std::size_t>(mesh.count / 3);
                else zombieRenderStats_.flashlightTriangles += visible.size() * static_cast<std::size_t>(mesh.count / 3);
            }
        }
    }
}

void Renderer::releaseZombies() noexcept {
    zombiePoseTransitions_.clear();
    zombieTextures_.releaseFrom();
    for (auto& batch : zombieBatches_) {
        glDeleteBuffers(1, &batch.woundBuffer);
        glDeleteTextures(1, &batch.woundTexture);
        const auto surfaceLevels = 1+batch.lods.size()+batch.severed.size();
        for (std::size_t level = 0; level < surfaceLevels+batch.closures.size(); ++level) {
            auto& geometry = level >= surfaceLevels ? batch.closures[level-surfaceLevels] :
                level == 0 ? static_cast<ZombieGeometry&>(batch) : level <= batch.lods.size() ?
                batch.lods[level-1] : batch.severed[level-batch.lods.size()-1];
            releaseMeshes(geometry.model);
            glDeleteBuffers(1, &geometry.instanceBuffer);
            for (const auto buffer : geometry.animationBuffers) glDeleteBuffers(1, &buffer);
            for (const auto texture : geometry.animationTextures) glDeleteTextures(1, &texture);
            for (const auto buffer : geometry.skinningBuffers) glDeleteBuffers(1, &buffer);
        }
        batch.palettes.reset();
    }
}

} // namespace viewer
