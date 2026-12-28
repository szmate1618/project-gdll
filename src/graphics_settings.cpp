#include "graphics_settings.hpp"
#include "settings_file.hpp"
#include "window_mode.hpp"
#include "renderer.hpp"
#include <GLFW/glfw3.h>

namespace viewer {
RuntimeGraphicsSettings::RuntimeGraphicsSettings(GLFWwindow* window, Renderer& renderer, const Model& model, bool fullscreen,
                                                glm::ivec2 resolution)
    : window_(window), renderer_(renderer), model_(model) {
    settings_.fullscreen = glfwGetWindowAttrib(window_, GLFW_VISIBLE) ? bool(glfwGetWindowAttrib(window_, GLFW_MAXIMIZED)) : fullscreen;
    const auto selected = resolution;
    for (std::size_t i = 0; i < renderResolutions.size(); ++i)
        if (renderResolutions[i] == selected) settings_.resolution = static_cast<int>(i);
    settings_.shadowCasters = renderer.shadowCasters();
    settings_.sunShadowResolution = renderer.sunShadowResolution();
    settings_.skipHighestDetail = renderer.skipHighestDetail();
    settings_.ambientOcclusion = renderer.ambientOcclusionQuality();
    settings_.vehicleLighting = renderer.vehicleLightingEnabled();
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
    return renderResolutions[settings_.resolution];
}
void RuntimeGraphicsSettings::setFullscreen(bool enabled) {
    // Hidden captures never occupy a monitor or change its desktop mode.
    if (!glfwGetWindowAttrib(window_, GLFW_VISIBLE)) return;
    if (enabled) maximizeApplicationWindow(window_);
    else glfwRestoreWindow(window_);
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
    const auto* lamps = renderer.warmMaterials(camera, model, birds);
    applyRendererSettings(renderer, model, settings);
    return lamps;
}

void RuntimeGraphicsSettings::apply(const GraphicsSettings& next) {
    updateRenderer(renderer_, model_, next, &settings_);
    if (next.fullscreen != settings_.fullscreen) setFullscreen(next.fullscreen);
    settings_ = next;
}
void RuntimeGraphicsSettings::syncDistantScenery(bool enabled) {
    if (enabled == (settings_.distantScenery != distantSceneryDisabledIndex)) return;
    auto next = settings_;
    next.distantScenery = enabled ? distantSceneryShortcutIndex : distantSceneryDisabledIndex;
    apply(next);
}
} // namespace viewer
