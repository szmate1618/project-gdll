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
    if (fullscreen && hidden) bounds = desktopBounds();
    // Position before showing to avoid flashing a window on another monitor.
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_DECORATED, GLFW_TRUE);
    glfwWindowHint(GLFW_MAXIMIZED, fullscreen && !hidden ? GLFW_TRUE : GLFW_FALSE);
    auto* window = glfwCreateWindow(bounds.size.x, bounds.size.y, title, nullptr, nullptr);
    if (window) {
        if (fullscreen) {
            const auto desktop = desktopBounds();
            glfwSetWindowPos(window, desktop.position.x, desktop.position.y);
        }
        if (!hidden) {
            glfwShowWindow(window);
            if (fullscreen) maximizeApplicationWindow(window);
        }
    }
    return window;
}

void maximizeApplicationWindow(GLFWwindow* window) {
    glfwMaximizeWindow(window);
}
}
