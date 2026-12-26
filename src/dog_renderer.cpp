#include "renderer.hpp"
#include "dog_layer.hpp"
#include "zombie_palette_cache.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
std::optional<DogShotTrace> Renderer::traceDogShot(glm::vec3 origin, glm::vec3 direction, const CollisionWorld& world) const {
    return dogSource_ ? dogSource_->traceShot(origin,direction,world,displayedDogSeconds_,&displayedDogs_) : std::nullopt;
}
void Renderer::uploadDogs(const DogLayer& dogs) {
    dogSource_ = &dogs;
    if (dogs.instances.empty()) return;
    GLint maximumTexels = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE,&maximumTexels);
    dogBatches_.resize(dogs.assets.size());
    dogPalettes_.resize(dogs.assets.size());
    for (std::size_t asset = 0; asset < dogs.assets.size(); ++asset) {
        auto& batch = dogBatches_[asset];
        dogPalettes_[asset] = std::make_unique<ZombiePaletteCache>(dogs.instances.size(),
            dogs.assets[asset].skeleton.size(),maximumTexels);
        batch.resize(1+dogs.lodAssets.at(asset).size());
        for (std::size_t level = 0; level < batch.size(); ++level)
            uploadZombieGeometry(level ? dogs.lodAssets[asset][level-1] : dogs.assets[asset],
                batch[level],dogs.instances.size(),maximumTexels);
    }
    checkErrors("dog upload");
}
void Renderer::prepareDogDraws(const Frustum& cameraFrustum, const Frustum* sun, const Frustum* flashlight,
        const Camera& camera, double seconds) {
    dogVisibleCount_ = 0;
    if (!dogSource_) return;
    displayedDogs_ = dogSource_->instances;
    displayedDogSeconds_ = seconds;
    for (auto& palette : dogPalettes_) palette->beginFrame();
    const float magnification = playerAttributes_ ? eyesightMagnification(
        camera.projection(float(width_) / float(height_))[1][1]) : 1.f;
    for (auto& batch : dogBatches_) for (auto& level : batch) {
        level.cameraInstances.clear(); level.earlyCameraInstances.clear();
        level.shadowInstances.clear(); level.flashlightInstances.clear();
    }
    for (std::size_t id = 0; id < dogSource_->instances.size(); ++id) {
        const auto& dog = dogSource_->instances[id];
        auto& displayed = displayedDogs_[id];
        displayed.removed = true;
        if (dog.removed) { dogPalettes_[dog.asset]->release(id); continue; }
        if (dog.ragdollBones.empty()) dogPalettes_[dog.asset]->release(id);
        auto& batch = dogBatches_.at(dog.asset);
        const auto& model = dogSource_->assets[dog.asset];
        const auto bounds = dog.ragdollBounds.value_or(dogWorldBounds(dogSource_->assetBounds[dog.asset],dog.transform));
        const auto center = (bounds.minimum+bounds.maximum)*.5f;
        const float distance = glm::length(center-camera.position());
        const float radius = glm::length(bounds.maximum-bounds.minimum)*.5f;
        const auto detail = dogCameraDetail(distance / magnification);
        const auto makeInstance = [&](std::size_t level, float hz) {
            const auto& asset = level ? dogSource_->lodAssets[dog.asset][level-1] : model;
            const auto* clip = dogAnimationClip(asset,dog);
            ZombieGPUInstance gpu{};
            gpu.transform = dog.transform; gpu.phase = dog.phase;
            gpu.clipFirstFrame = clip ? float(clip->firstFrame) : 0;
            gpu.clipFrameCount = clip ? float(clip->frameCount) : 0;
            gpu.animationFrame = dogAnimationFrame(asset,dog,seconds,hz);
            gpu.animationStep = hz > 0 ? 1.f : 0.f;
            if (!dog.ragdollBones.empty()) {
                gpu.liveSkinning = 1;
                gpu.boneBase = dogPalettes_[dog.asset]->request(id,dog.ragdollRevision,dog.ragdollBones);
            }
            return gpu;
        };
        bool inCameraRange = distance-radius <= dogDrawDistance_;
        if (playerAttributes_) {
            const auto rootOffset = (dog.ragdollBounds ? center : glm::vec3(dog.transform[3])) - camera.position();
            const float limit = std::min(actorEyesight_.invisibleDistance, dogDrawDistance_ * magnification);
            inCameraRange = glm::dot(rootOffset, rootOffset) < limit * limit;
        }
        if (inCameraRange && cameraFrustum.intersects(bounds.minimum,bounds.maximum)) {
            const auto minimumLevel = skipHighestDetail_ ? std::size_t(1) : std::size_t(0);
            const auto level = std::min(std::max(detail.level, minimumLevel), batch.size()-1);
            const auto gpu = makeInstance(level,detail.animationHz);
            displayed.removed = false; displayed.displayedAnimationFrame = gpu.animationFrame;
            if (sceneStats_.surfaces.active && (!playerAttributes_ ||
                    glm::distance(glm::vec3(gpu.transform[3]),camera.position()) < actorEyesight_.opaqueDistance-.01f))
                batch[level].earlyCameraInstances.push_back(gpu);
            else batch[level].cameraInstances.push_back(gpu);
            ++dogVisibleCount_;
        }
        const auto shadowLevel = std::min(std::size_t(1),batch.size()-1);
        if (sun && sun->intersects(bounds.minimum,bounds.maximum))
            batch[shadowLevel].shadowInstances.push_back(makeInstance(shadowLevel,20));
        if (flashlight && flashlight->intersects(bounds.minimum,bounds.maximum))
            batch[shadowLevel].flashlightInstances.push_back(makeInstance(shadowLevel,20));
    }
    for (auto& palette : dogPalettes_) palette->flush();
}
void Renderer::drawDogs(ZombiePass pass) {
    if (!dogSource_ || dogBatches_.empty()) return;
    // The camera's unwounded program and the shadow program are already lit by
    // the caller. Dogs have independent geometry/animation/instance buffers.
    if (pass == ZombiePass::Camera) {
        const bool live = std::any_of(dogPalettes_.begin(), dogPalettes_.end(),
            [](const auto& palette) { return palette->stats().needed; });
        selectReceiverShader(live ? ActorMode::Mixed : ActorMode::Baked, playerAttributes_.has_value());
    }
    else if (pass != ZombiePass::Surface) selectBasicShader();
    glUniform1i(zombieSaturationRampLocation_, GL_FALSE);
    glUniform1i(instancedLocation_,GL_TRUE); glUniform1i(animatedLocation_,GL_TRUE);
    glUniform1i(animationLocation_,1); glUniform1i(skinningLocation_,GL_FALSE);
    glUniform1i(skinningBonesLocation_,2);
    glUniform1i(zombieCullBackfacesLocation_,GL_FALSE);
    for (std::size_t asset = 0; asset < dogBatches_.size(); ++asset) for (auto& geometry : dogBatches_[asset]) {
        const auto& visible = pass == ZombiePass::Surface ? geometry.earlyCameraInstances :
            pass == ZombiePass::Camera ? geometry.cameraInstances :
            pass == ZombiePass::SunShadow ? geometry.shadowInstances : geometry.flashlightInstances;
        if (visible.empty()) continue;
        glBindBuffer(GL_ARRAY_BUFFER,geometry.instanceBuffer);
        glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(dogSource_->instances.size()*sizeof(ZombieGPUInstance)),nullptr,GL_STREAM_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER,0,static_cast<GLsizeiptr>(visible.size()*sizeof(ZombieGPUInstance)),visible.data());
        glUniform1i(animationCountLocation_,geometry.frameCount);
        for (std::size_t p = 0; p < geometry.model.meshes.size(); ++p) {
            const auto& mesh = geometry.model.meshes[p];
            applyMaterial(geometry.model,mesh.material,false);
            glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_BUFFER,geometry.animationTextures[p]);
            glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_BUFFER,dogPalettes_[asset]->texture());
            glActiveTexture(GL_TEXTURE0);
            glUniform1i(skinningLocation_,geometry.skinningEnabled[p]);
            glUniform1i(skinningBoneCountLocation_,geometry.skinningBoneCount);
            const auto layout = geometry.animationLayouts[p];
            glUniform3i(animationLayoutLocation_, layout.x, layout.y, layout.z);
            glBindVertexArray(mesh.vao);
            glDrawElementsInstanced(GL_TRIANGLES,mesh.count,GL_UNSIGNED_INT,nullptr,static_cast<GLsizei>(visible.size()));
            if (pass == ZombiePass::Surface) sceneStats_.surfaces.actorTriangles += visible.size() * (mesh.count/3);
        }
    }
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_BUFFER,0);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_BUFFER,0);
    glActiveTexture(GL_TEXTURE0); glBindBuffer(GL_ARRAY_BUFFER,0);
    glUniform1i(animatedLocation_,GL_FALSE); glUniform1i(instancedLocation_,GL_FALSE);
    glFrontFace(GL_CCW);
}
void Renderer::releaseDogs() noexcept {
    for (auto& batch : dogBatches_) for (auto& geometry : batch) {
        releaseModel(geometry.model);
        glDeleteBuffers(1,&geometry.instanceBuffer);
        for (const auto buffer : geometry.animationBuffers) glDeleteBuffers(1,&buffer);
        for (const auto texture : geometry.animationTextures) glDeleteTextures(1,&texture);
        for (const auto buffer : geometry.skinningBuffers) glDeleteBuffers(1,&buffer);
    }
    dogBatches_.clear(); dogSource_ = nullptr;
    dogPalettes_.clear();
}
} // namespace viewer
