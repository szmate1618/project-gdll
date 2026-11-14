#include "graphics_settings.hpp"
#include "settings_file.hpp"
#include "window_mode.hpp"
#include "renderer.hpp"
#include <GLFW/glfw3.h>

namespace viewer {
RuntimeGraphicsSettings::RuntimeGraphicsSettings(GLFWwindow* window, Renderer& renderer, bool fullscreen,
                                                glm::ivec2 resolution)
    : window_(window), renderer_(renderer) {
    settings_.fullscreen = glfwGetWindowAttrib(window_, GLFW_VISIBLE) ? !glfwGetWindowAttrib(window_, GLFW_DECORATED) : fullscreen;
    windowSize_ = resolution;
    const auto selected = resolution;
    for (std::size_t i = 0; i < renderResolutions.size(); ++i)
        if (renderResolutions[i] == selected) settings_.resolution = static_cast<int>(i);
    settings_.shadowCasters = renderer.shadowCasters();
    settings_.skipHighestDetail = renderer.skipHighestDetail();
    if (renderer.distantSceneCacheEnabled())
        for (std::size_t i = 0; i < distantSceneryDistances.size(); ++i)
            if (distantSceneryDistances[i] == renderer.distantSceneDistance()) settings_.distantScenery = static_cast<int>(i);
    if (!settings_.fullscreen) {
        glfwGetWindowPos(window_, &windowPosition_.x, &windowPosition_.y);
        glfwGetWindowSize(window_, &windowSize_.x, &windowSize_.y);
    }
}
glm::ivec2 RuntimeGraphicsSettings::renderSize() const {
    return renderResolutions[settings_.resolution];
}
void RuntimeGraphicsSettings::setFullscreen(bool enabled) {
    // Hidden captures never occupy a monitor or change its desktop mode.
    if (!glfwGetWindowAttrib(window_, GLFW_VISIBLE)) return;
    if (enabled) {
        glfwGetWindowPos(window_, &windowPosition_.x, &windowPosition_.y);
        glfwGetWindowSize(window_, &windowSize_.x, &windowSize_.y);
        enterWindowedFullscreen(window_);
    } else {
        // Remap so desktops release their fullscreen geometry constraints before
        // restoring the decorated window. The OpenGL context stays intact.
        glfwHideWindow(window_);
        glfwSetWindowAttrib(window_, GLFW_DECORATED, GLFW_TRUE);
        glfwSetWindowMonitor(window_, nullptr, windowPosition_.x, windowPosition_.y,
                             windowSize_.x, windowSize_.y, GLFW_DONT_CARE);
        glfwShowWindow(window_);
    }
}
void RuntimeGraphicsSettings::apply(const GraphicsSettings& next) {
    validateGraphicsSettings(next);
    if (next.fullscreen != settings_.fullscreen) setFullscreen(next.fullscreen);
    if (next.distantScenery != settings_.distantScenery) {
        renderer_.setDistantSceneDistance(distantSceneryDistances[next.distantScenery]);
        renderer_.setDistantSceneCache(next.distantScenery != distantSceneryDisabledIndex);
    }
    renderer_.setShadowCasters(next.shadowCasters);
    renderer_.setSkipHighestDetail(next.skipHighestDetail);
    settings_ = next;

}
void RuntimeGraphicsSettings::syncDistantScenery(bool enabled) {
    if (enabled == (settings_.distantScenery != distantSceneryDisabledIndex)) return;
    auto next = settings_;
    next.distantScenery = enabled ? distantSceneryShortcutIndex : distantSceneryDisabledIndex;
    apply(next);
}
} // namespace viewer
