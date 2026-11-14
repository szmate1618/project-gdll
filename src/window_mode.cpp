#include "window_mode.hpp"
#include <GLFW/glfw3.h>
#include <stdexcept>

namespace viewer {
namespace {
struct DesktopBounds {
    glm::ivec2 position, size;
};
DesktopBounds desktopBounds() {
    auto* monitor = glfwGetPrimaryMonitor();
    const auto* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
    if (!mode) throw std::runtime_error("Cannot find a monitor for fullscreen mode");
    DesktopBounds bounds{{0, 0}, {mode->width, mode->height}};
    glfwGetMonitorPos(monitor, &bounds.position.x, &bounds.position.y);
    return bounds;
}
}

GLFWwindow* createApplicationWindow(glm::ivec2 size, const char* title, bool fullscreen, bool hidden) {
    DesktopBounds bounds{{0, 0}, size};
    if (fullscreen) bounds = desktopBounds();
    // Position before showing to avoid flashing a window on another monitor.
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_DECORATED, fullscreen ? GLFW_FALSE : GLFW_TRUE);
    auto* window = glfwCreateWindow(bounds.size.x, bounds.size.y, title, nullptr, nullptr);
    if (window) {
        if (fullscreen) glfwSetWindowPos(window, bounds.position.x, bounds.position.y);
        if (!hidden) {
            glfwShowWindow(window);
            // A desktop may constrain a newly mapped window to its work area.
            // Apply the full monitor bounds once the window is visible.
            if (fullscreen) enterWindowedFullscreen(window);
        }
    }
    return window;
}

void enterWindowedFullscreen(GLFWwindow* window) {
    const auto bounds = desktopBounds();
    glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_FALSE);
    glfwSetWindowMonitor(window, nullptr, bounds.position.x, bounds.position.y,
                         bounds.size.x, bounds.size.y, GLFW_DONT_CARE);
}
}
