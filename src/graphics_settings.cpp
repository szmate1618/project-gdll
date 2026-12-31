#include "graphics_settings.hpp"
#include "settings_file.hpp"
#include "renderer.hpp"

namespace viewer {
RuntimeGraphicsSettings::RuntimeGraphicsSettings(GLFWwindow* window, Renderer& renderer, const Model& model,
                                                const GraphicsSettings& startup)
    : window_(window, startup.windowMode, startup.renderSize()), renderer_(renderer), model_(model), settings_(startup) {
    settings_.windowMode = window_.mode();
    settings_.shadowCasters = renderer.shadowCasters();
    settings_.sunShadowResolution = renderer.sunShadowResolution();
    settings_.skipHighestDetail = renderer.skipHighestDetail();
    settings_.ambientOcclusion = renderer.ambientOcclusionQuality();
    settings_.vehicleLighting = renderer.vehicleLightingEnabled();
    settings_.remoteHeadlightRange = renderer.remoteHeadlightRange();
    settings_.sceneryAtlas = renderer.sceneryAtlasEnabled();
    settings_.predictiveScenery = renderer.predictiveSceneryEnabled();
    settings_.gpuQueueLimit = renderer.frameQueue().limit();
    settings_.cosmeticDetail = renderer.cosmeticDetail();
    settings_.distantScenery = distantSceneryDisabledIndex;
    if (renderer.distantSceneCacheEnabled())
        for (std::size_t i = 0; i < distantSceneryDistances.size(); ++i)
            if (distantSceneryDistances[i] == renderer.distantSceneDistance()) settings_.distantScenery = static_cast<int>(i);
}
glm::ivec2 RuntimeGraphicsSettings::renderSize() const {
    return settings_.renderSize();
}
namespace {
void updateRenderer(Renderer& renderer, const Model& model, const GraphicsSettings& next,
                    const GraphicsSettings* previous) {
    validateGraphicsSettings(next);
    renderer.setSunShadowResolution(next.sunShadowResolution);
    renderer.setSceneryAtlas(next.sceneryAtlas);
    renderer.setPredictiveScenery(next.predictiveScenery);
    renderer.frameQueue().setLimit(next.gpuQueueLimit);
    const bool distant = next.distantScenery != distantSceneryDisabledIndex;
    // Reapplying unrelated settings must not invalidate the current image.
    if (renderer.distantSceneCacheEnabled() != distant) renderer.setDistantSceneCache(distant);
    renderer.setDistantSceneDistance(distantSceneryDistances[next.distantScenery]);
    // The viewer can override individual casters and flashlight shadows.
    // The cumulative slider cannot represent all those combinations.
    if (!previous || previous->shadowCasters != next.shadowCasters)
        renderer.setShadowCasters(next.shadowCasters);
    renderer.setSkipHighestDetail(next.skipHighestDetail);
    renderer.setAmbientOcclusion(next.ambientOcclusion);
    renderer.setVehicleLighting(next.vehicleLighting);
    renderer.setRemoteHeadlightRange(next.remoteHeadlightRange);
    renderer.setCosmeticDetail(next.cosmeticDetail, model);
}
} // namespace
void applyRendererSettings(Renderer& renderer, const Model& model, const GraphicsSettings& next) {
    updateRenderer(renderer, model, next, nullptr);
}
const StreetlightRenderer* initializeRendererSettings(Renderer& renderer, const Model& model,
    const GraphicsSettings& settings, const Camera& camera, const VehicleLayer& vehicles, BirdRenderer* birds) {
    renderer.resize(128, 72);
    renderer.updateVehicles(vehicles);
    // Include the flashlight's detailed actor silhouettes in the loading draws.
    renderer.setShadowCasters(settings.shadowCasters);
    const auto* lamps = renderer.warmMaterials(camera, model, birds, settings.cosmeticDetail);
    applyRendererSettings(renderer, model, settings);
    return lamps;
}

void RuntimeGraphicsSettings::apply(const GraphicsSettings& next) {
    updateRenderer(renderer_, model_, next, &settings_);
    window_.setMode(next.windowMode);
    settings_ = next;
}
void RuntimeGraphicsSettings::syncDistantScenery(bool enabled) {
    if (enabled == (settings_.distantScenery != distantSceneryDisabledIndex)) return;
    auto next = settings_;
    next.distantScenery = enabled ? distantSceneryShortcutIndex : distantSceneryDisabledIndex;
    apply(next);
}
} // namespace viewer
