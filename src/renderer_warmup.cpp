#include "renderer.hpp"
#include "boid/bird_renderer.hpp"
#include "ground_detail.hpp"
#include "streetlight_renderer.hpp"
#include "world_shading.hpp"

#include <algorithm>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {

void Renderer::warmInteriorDraws() {
    if (!groundSource_) return;
    // The first furnished room switches the general program from ordinary
    // floor meshes to instanced props. On Radeon, warming either draw alone
    // still left a first-use stall. Reuse an opaque town mesh and the item
    // box so loading doesn't activate a room or create any physics bodies.
    selectBasicShader();
    const auto solid = std::find_if(sceneDraws_.begin(), sceneDraws_.end(), [&](const DrawGPU& source) {
        const auto& mesh = model_.meshes[source.primitive];
        return source.surface == GroundSurface::None && mesh.vao && mesh.count &&
               material(model_, mesh.material).alphaMode == "OPAQUE";
    });
    if (solid != sceneDraws_.end()) draw(*solid);

    const auto& box = droppedModels_[weaponIds.size()];
    const auto pose = glm::translate(glm::mat4(1), treeViewEye_ + 3.f * treeViewForward_);
    glBindBuffer(GL_ARRAY_BUFFER, box.instances);
    glBufferData(GL_ARRAY_BUFFER, sizeof(pose), glm::value_ptr(pose), GL_STREAM_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glUniform1i(materials_->propHighlights, GL_TRUE);
    drawDroppedWeapons({{{&box, 1}}});
    glUniform1i(materials_->propHighlights, GL_FALSE);
    glBindVertexArray(0);
}

void Renderer::prepareIdleFlashlightCaster() {
    // Multiplayer slots can all be dormant until the first snapshot. Exercise
    // the real animated depth draw once, even when the beam starts empty.
    if (zombieGpuCrowd_ || zombieRenderStats_.flashlightLevels[0]) return;
    for (auto& batch : zombieBatches_) {
        if (!batch.count) continue;
        ZombieGPUInstance idle{};
        idle.transform = glm::mat4(1);
        idle.animationStep = 1;
        idle.boneBase = -1;
        // Only this hidden view's light list changes. prepareZombieDraws
        // clears it before the next view without publishing a camera pose.
        batch.flashlightInstances.push_back(idle);
        break;
    }
}

const StreetlightRenderer* Renderer::warmMaterials(const Camera& camera, const Model& model, BirdRenderer* birds,
                                                  CosmeticDetail startupDetail) {
    // The driver can defer work until a draw uses actual geometry and
    // textures. These hidden views never advance simulation or presentation.
    const auto draw = [&](const Camera& view, CosmeticDetail detail) {
        setCosmeticDetail(detail, model);
        render(view, 0., {}, 0.);
    };
    const auto saved = dayNight_;
    dayNight_ = dayNightLighting(12);
    // Low, Cached and Full share a program. Warm the animated flashlight
    // shadow only for the program that will be used on entering play.
    const auto interiors = [this,startupDetail] {
        warmInteriorDraws();
        if (materials_->vehicles.id && !vehicleAssets_.empty() &&
            (cosmeticDetail_ == CosmeticDetail::Off) == (startupDetail == CosmeticDetail::Off)) {
            bindBasicProgram(materials_->vehicles);
            applyBasicSamplersAndVisibility();
            warmVehicleDraws();
            selectBasicShader();
        }
    };
    setCosmeticDetail(CosmeticDetail::Off, model);
    renderFrame(camera, 0., interiors, 0., [birds](const glm::mat4&) {
        if (birds) birds->warmDiveShadows();
    }, startupDetail == CosmeticDetail::Off);
    setCosmeticDetail(CosmeticDetail::Low, model);
    renderFrame(camera, 0., interiors, 0., {}, startupDetail != CosmeticDetail::Off);

    // In particular, a forest start may not submit any close cars. Use
    // a real instance so the daylight programs see glass and wheel meshes.
    Camera street = camera;
    if (!vehicleStats_.levels[0]) {
        const auto car = std::find_if(vehicleInstances_.begin(), vehicleInstances_.end(),
            [](const auto& vehicle) { return vehicle.lods && !vehicle.lods->empty(); });
        if (car != vehicleInstances_.end()) {
            street.setPosition(car->center + glm::vec3(0, 1, 6));
            street = street.aimed(car->center - street.position());
            draw(street, CosmeticDetail::Off);
            draw(street, CosmeticDetail::Low);
        }
    }

    // The first player target already prepared the shared crowd depth program.
    draw(street, CosmeticDetail::Cached);

    // One ordinary view need not trigger either the wall or ground path.
    // Looking down requests ground pages, populated one layer per frame.
    Camera wall;
    if (worldShading_->frameWall(wall)) {
        draw(wall, CosmeticDetail::Off);
        draw(wall, CosmeticDetail::Full);
        draw(wall, CosmeticDetail::Cached);
    }
    if (groundFieldEnabled()) {
        const auto ground = street.aimed({0, -1, -.1f});
        draw(ground, CosmeticDetail::Cached);
        draw(ground, CosmeticDetail::Cached);
    }

    std::optional<Camera> litView;
    if (!streetlightPoles_.empty()) {
        if (!streetlights_)
            streetlights_ = std::make_unique<StreetlightRenderer>(streetlightPoles_, shaderDirectory_);
        litView = streetlights_->warmupCamera(camera, vehicleVisibility_);
    }
    // A renderer without player attributes skips the eyesight variants
    // in the night draws below.
    if (litView && !playerAttributes_ && (!zombieBatches_.empty() || !dogBatches_.empty())) {
        streetlights_->surface(shaderDirectory_, false, true, false);
        if (!zombieBatches_.empty()) streetlights_->surface(shaderDirectory_, true, true, false);
    }
    // Night uses a separate lighting path even on maps without lamps.
    // Leaving Cached here also discards all the temporary material pages.
    dayNight_ = dayNightLighting(0);
    const auto& night = litView ? *litView : street;
    // The light pool can be empty at load. Exercise the real receivers
    // while their sampler bindings and the disposable scene target are live.
    const auto receivers = [this,startupDetail] {
        if (!streetlightFrame_ ||
            (cosmeticDetail_ == CosmeticDetail::Off) != (startupDetail == CosmeticDetail::Off)) return;
        if (!vehicleAssets_.empty()) {
            selectReceiverShader(ActorMode::Mixed, false);
            warmVehicleDraws();
        }
        if (playerAttributes_ && !zombieBatches_.empty()) {
            glEnable(GL_BLEND);
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
            selectReceiverShader(ActorMode::Mixed, true);
            warmZombieMesh(zombieBatches_.front(), false);
            selectReceiverShader(ActorMode::Wounded, true);
            warmWoundedDraws();
            glDisable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
        selectBasicShader();
        checkErrors("streetlight draw preparation");
    };
    for (auto detail : {CosmeticDetail::Off, CosmeticDetail::Full}) {
        setCosmeticDetail(detail, model);
        render(night, 0., receivers, 0.);
    }
    if (groundDetail_) groundDetail_->center.reset();
    dayNight_ = saved;
    return litView ? streetlights_.get() : nullptr;
}

} // namespace viewer
