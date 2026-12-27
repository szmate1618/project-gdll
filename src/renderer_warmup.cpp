#include "renderer.hpp"
#include "ground_detail.hpp"
#include "streetlight_renderer.hpp"
#include "world_shading.hpp"

#include <algorithm>

namespace viewer {

const StreetlightRenderer* Renderer::warmMaterials(const Camera& camera, const Model& model) {
    // The driver can defer work until a draw uses actual geometry and
    // textures. These hidden views never advance simulation or presentation.
    const auto draw = [&](const Camera& view, CosmeticDetail detail) {
        setCosmeticDetail(detail, model);
        render(view, 0., {}, 0.);
    };
    const auto saved = dayNight_;
    dayNight_ = dayNightLighting(12);
    draw(camera, CosmeticDetail::Off);
    draw(camera, CosmeticDetail::Low);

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

    setCosmeticDetail(CosmeticDetail::Cached, model);
    render(street, 0., [&] { warmCrowdDepth(street); }, 0.);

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
    // The client receives player attributes after loading. Prepare the lit
    // actor programs even if the first snapshot has not arrived yet.
    if (litView && (!zombieBatches_.empty() || !dogBatches_.empty())) {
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
