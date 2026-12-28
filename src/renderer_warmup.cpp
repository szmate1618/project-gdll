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

const StreetlightRenderer* Renderer::warmMaterials(const Camera& camera, const Model& model, BirdRenderer* birds) {
    // The driver can defer work until a draw uses actual geometry and
    // textures. These hidden views never advance simulation or presentation.
    const auto draw = [&](const Camera& view, CosmeticDetail detail, const std::function<void()>& opaque = {},
                          const std::function<void(const glm::mat4&)>& npcShadows = {}) {
        setCosmeticDetail(detail, model);
        render(view, 0., opaque, 0., npcShadows);
    };
    const auto saved = dayNight_;
    dayNight_ = dayNightLighting(12);
    // Interior draws share a program across Low, Cached and Full. Off has its own.
    const auto interiors = [this] { warmInteriorDraws(); };
    draw(camera, CosmeticDetail::Off, interiors, [birds](const glm::mat4&) {
        if (birds) birds->warmDiveShadows();
    });
    draw(camera, CosmeticDetail::Low, interiors);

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
    draw(night, CosmeticDetail::Off);
    draw(night, CosmeticDetail::Full);
    if (groundDetail_) groundDetail_->center.reset();
    dayNight_ = saved;
    return litView ? streetlights_.get() : nullptr;
}

} // namespace viewer
