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
    settings_.skipHighestDetail = renderer.skipHighestDetail();
    settings_.ambientOcclusion = renderer.ambientOcclusionEnabled();
    settings_.sceneryAtlas = renderer.sceneryAtlasEnabled();
    settings_.predictiveScenery = renderer.predictiveSceneryEnabled();
    settings_.gpuQueueLimit = renderer.frameQueue().limit();
    settings_.worldShadingCache = renderer.worldShadingCacheEnabled();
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
void RuntimeGraphicsSettings::apply(const GraphicsSettings& next) {
    validateGraphicsSettings(next);
    if (next.fullscreen != settings_.fullscreen) setFullscreen(next.fullscreen);
    if (next.distantScenery != settings_.distantScenery) {
        renderer_.setDistantSceneDistance(distantSceneryDistances[next.distantScenery]);
        renderer_.setDistantSceneCache(next.distantScenery != distantSceneryDisabledIndex);
    }
    renderer_.setSceneryAtlas(next.sceneryAtlas);
    renderer_.setPredictiveScenery(next.predictiveScenery);
    renderer_.frameQueue().setLimit(next.gpuQueueLimit);
    renderer_.setWorldShadingCache(next.worldShadingCache, model_);
    renderer_.setShadowCasters(next.shadowCasters);
    renderer_.setSkipHighestDetail(next.skipHighestDetail);
    renderer_.setAmbientOcclusion(next.ambientOcclusion);
    settings_ = next;
}
void RuntimeGraphicsSettings::syncDistantScenery(bool enabled) {
    if (enabled == (settings_.distantScenery != distantSceneryDisabledIndex)) return;
    auto next = settings_;
    next.distantScenery = enabled ? distantSceneryShortcutIndex : distantSceneryDisabledIndex;
    apply(next);
}
} // namespace viewer
