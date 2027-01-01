#include "renderer.hpp"
#include "blood_mist_renderer.hpp"
#include "particle_draw_state.hpp"
#include "visibility_buffer.hpp"
#include "zombie_gore_geometry.hpp"
#include "zombie_wound_surface.hpp"

#include <algorithm>
#include <stdexcept>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
void Renderer::updateZombieWound(std::size_t id, ZombieBatch& batch, ZombieGPUInstance& instance) {
    const auto& source = zombieSource_->instances[id];
    const auto* wound = source.removed ? nullptr : zombieSource_->wounds().find(id);
    auto row = batch.woundRows.find(id);
    instance.woundBase = 0;
    if (!wound) {
        if (row != batch.woundRows.end()) {
            batch.freeWoundRows.push_back(row->second.offset);
            batch.woundRows.erase(row);
        }
        return;
    }
    if (row != batch.woundRows.end() && row->second.revision == wound->revision &&
        row->second.severedJoint == source.severedJoint) {
        instance.woundBase = float(row->second.offset + 1);
        return;
    }
    const auto variant = std::size_t(source.severedJoint+1);
    const auto& asset = source.severedJoint < 0 ? zombieSource_->assets.at(source.asset) :
        zombieSource_->dismembermentAssets.at(source.asset).meshes.at(std::size_t(source.severedJoint));
    const auto& surface = batch.woundSurfaces.at(variant);
    const auto mask = ZombieWounds::surfaceMask(asset,surface,*wound,source.severedJoint < 0);
    if (mask.size() > batch.woundStride || batch.woundStride == 0)
        throw std::runtime_error("Zombie wound mask does not match its geometry");
    ZombieWound displayedWound;
    displayedWound.revision = wound->revision;
    displayedWound.removedTriangles = wound->removedTriangles;
    displayedWound.vertexMask = wound->vertexMask;
    bool grew = false;
    if (row == batch.woundRows.end()) {
        if (batch.freeWoundRows.empty()) {
            const auto oldSize = batch.woundBytes.size();
            const auto slots = std::max(std::size_t(1), oldSize / batch.woundStride);
            const auto available = batch.woundLimit / batch.woundStride;
            const auto newSlots = std::min(slots * 2, available);
            if (newSlots <= oldSize / batch.woundStride)
                throw std::runtime_error("Zombie wound masks exceed GPU texture-buffer capacity");
            batch.woundBytes.resize(newSlots * batch.woundStride);
            for (std::size_t offset = oldSize; offset < batch.woundBytes.size(); offset += batch.woundStride)
                batch.freeWoundRows.push_back(offset);
            grew = true;
        }
        const auto offset = batch.freeWoundRows.back();
        batch.freeWoundRows.pop_back();
        row = batch.woundRows.emplace(id, ZombieBatch::WoundRow{offset, 0, -1, {}}).first;
    }
    const auto offset = row->second.offset;
    std::copy(mask.begin(), mask.end(), batch.woundBytes.begin() + offset);
    if (!batch.woundBuffer) {
        glGenBuffers(1, &batch.woundBuffer);
        glGenTextures(1, &batch.woundTexture);
    }
    glBindBuffer(GL_TEXTURE_BUFFER, batch.woundBuffer);
    if (grew) glBufferData(GL_TEXTURE_BUFFER, GLsizeiptr(batch.woundBytes.size()), batch.woundBytes.data(), GL_DYNAMIC_DRAW);
    else glBufferSubData(GL_TEXTURE_BUFFER, GLintptr(offset), GLsizeiptr(mask.size()), mask.data());
    glBindTexture(GL_TEXTURE_BUFFER, batch.woundTexture);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_R8UI, batch.woundBuffer);
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
    row->second.revision = wound->revision;
    row->second.severedJoint = source.severedJoint;
    row->second.displayedWound = std::move(displayedWound);
    instance.woundBase = float(offset + 1);
}

void Renderer::warmZombieMesh(const ZombieGeometry& geometry, bool torsoBackfaces) {
    if (geometry.model.meshes.empty()) return;
    setZombieInstanceUniforms(false);
    // Frame zero uses baked positions and needs no live palette or wound
    // row. Normal draws replace this buffer before reading any instances.
    ZombieGPUInstance instance{};
    instance.transform = glm::mat4(1);
    instance.animationStep = 1;
    glBindBuffer(GL_ARRAY_BUFFER, geometry.instanceBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(instance), &instance, GL_STREAM_DRAW);
    glUniform1i(animationCountLocation_, geometry.frameCount);
    bindZombieMesh(geometry, 0, 0, torsoBackfaces);
    glDrawElementsInstanced(GL_TRIANGLES, geometry.model.meshes.front().count, GL_UNSIGNED_INT, nullptr, 1);
}

void Renderer::warmWoundedDraws() {
    const auto& batch = zombieBatches_.front();
    if (!batch.severed.empty()) warmZombieMesh(batch.severed.front(), false);
    warmZombieMesh(batch, true);
}

void Renderer::warmCombatDraws() {
    // Linking alone leaves driver work until the first indexed draw. Use a
    // real mesh for each animation format. A single triangle can take a
    // different driver path even with the same program and vertex array.
    const ParticleDrawState state;
    GLint viewport[4], winding, animation, palette, unpackAlignment;
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetIntegerv(GL_FRONT_FACE, &winding);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpackAlignment);
    glActiveTexture(GL_TEXTURE1);
    glGetIntegerv(GL_TEXTURE_BINDING_BUFFER, &animation);
    glActiveTexture(GL_TEXTURE2);
    glGetIntegerv(GL_TEXTURE_BINDING_BUFFER, &palette);
    glViewport(0, 0, 1, 1);
    const glm::mat4 identity(1);
    const auto prepare = [&] {
        applyBasicSamplersAndVisibility();
        glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, glm::value_ptr(identity));
        glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, glm::value_ptr(identity));
    };
    const auto draw = [&](GLint eyesight) {
        prepare();
        glUniform3f(eyesight, 1, 1, 2);
        warmZombieMesh(zombieBatches_.front(), false);
    };
    glDisable(GL_BLEND);
    draw(selectReceiverShader(ActorMode::Mixed, true));
    draw(selectReceiverShader(ActorMode::Baked, true));
    if (earlyCrowd_ && opaqueCrowd_ && !opaqueCrowd_->visibility) {
        // drawCrowdDepth uses the opaque program with color writes off.
        // Some drivers defer that variant even after drawing actors in color.
        bindBasicProgram(opaqueCrowd_->program, opaqueCrowd_->uniforms);
        GLboolean color[4];
        glGetBooleani_v(GL_COLOR_WRITEMASK, 0, color);
        glColorMaski(0, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        draw(opaqueCrowd_->eyesight);
        // The daylight color pass has a separate driver variant.
        glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        draw(opaqueCrowd_->eyesight);
        glColorMaski(0, color[0], color[1], color[2], color[3]);
    }
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    const auto wounded = selectReceiverShader(ActorMode::Wounded, true);
    prepare();
    glUniform3f(wounded, 1, 1, 2);
    warmWoundedDraws();
    glDisable(GL_BLEND);
    selectBasicShader();
    prepare();
    std::array<std::vector<glm::mat4>, 3> contents;
    contents[0].push_back(identity);
    submitWoundContents(contents);
    materialState_.reset();
    const Camera camera;
    bloodMist_ = std::make_unique<BloodMistRenderer>(shaderDirectory_);
    bloodMist_->draw(camera, 1, {{0, camera.position() + camera.direction()}}, glm::vec3(1));
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_BUFFER, animation);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_BUFFER, palette);
    glFrontFace(winding);
    glPixelStorei(GL_UNPACK_ALIGNMENT, unpackAlignment);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    checkErrors("combat draw preparation");
}

void Renderer::drawWoundContents(const glm::mat4& projectionView) {
    if (!zombieSource_) return;
    const auto objects = zombieSource_->woundContents();
    if (objects.empty()) return;
    const Frustum frustum(projectionView);
    std::array<std::vector<glm::mat4>,3> visible;
    const auto append=[&](std::size_t kind,const glm::mat4& matrix) {
        const auto center = glm::vec3(matrix[3]);
        const auto extent = (glm::abs(glm::vec3(matrix[0]))+glm::abs(glm::vec3(matrix[1]))+glm::abs(glm::vec3(matrix[2])))*.5f;
        if (frustum.intersects(center-extent,center+extent)) visible[kind].push_back(matrix);
    };
    for (const auto& pose : objects) {
        if (pose.rope()) {
            for (std::size_t i=0; i<pose.segments; ++i)
                append(2,zombieRopeTransform(pose.points[i],pose.points[i+1]));
        } else append(pose.brain() ? 1 : 0,pose.pieceTransform());
    }
    submitWoundContents(visible);
}

void Renderer::submitWoundContents(const std::array<std::vector<glm::mat4>, 3>& visible) {
    const glm::mat4 identity(1);
    glUniformMatrix4fv(modelLocation_, 1, GL_FALSE, glm::value_ptr(identity));
    glUniform1i(instancedLocation_, GL_TRUE);
    glUniform1i(animatedLocation_, GL_FALSE);
    // This program also casts actor shadows. An inherited animation format
    // can trigger another driver variant even for these rigid pieces.
    glUniform3i(animationLayoutLocation_, 0, 0, 0);
    glUniform1i(treeCanopyLocation_, GL_FALSE);
    for (std::size_t i=0; i<visible.size(); ++i) {
        if (visible[i].empty()) continue;
        auto& model=woundContentsModels_[i];
        auto& buffer=woundContentsBuffers_[i];
        if (model.meshes.empty()) {
            uploadModel(i==2 ? zombieRopeSegment() : zombieCavityContents(i==1),model);
            setupInstanceMatrices(model,buffer);
        }
        glBindBuffer(GL_ARRAY_BUFFER,buffer);
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(visible[i].size()*sizeof(glm::mat4)),visible[i].data(),GL_STREAM_DRAW);
        const auto& mesh=model.meshes.front();
        applyMaterial(model,mesh.material,false);
        glBindVertexArray(mesh.vao);
        glDrawElementsInstanced(GL_TRIANGLES,mesh.count,GL_UNSIGNED_INT,nullptr,GLsizei(visible[i].size()));
    }
    glUniform1i(instancedLocation_, GL_FALSE);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glFrontFace(GL_CCW);
}
void Renderer::releaseWoundContents() noexcept {
    for (auto& model : woundContentsModels_) releaseModel(model);
    glDeleteBuffers(GLsizei(woundContentsBuffers_.size()),woundContentsBuffers_.data());
    woundContentsBuffers_.fill(0);
}
} // namespace viewer
