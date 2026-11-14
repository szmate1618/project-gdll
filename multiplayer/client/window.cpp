#include "window.hpp"
#include "window_mode.hpp"
#include <GLFW/glfw3.h>
#include <stdexcept>

namespace multiplayer {
GLFWwindow* createClientWindow(const ClientDisplay& display, bool hidden) {
    if (!glfwInit()) throw std::runtime_error("Cannot initialize GLFW; --headless is available for network checks");
    try {
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        auto* window = viewer::createApplicationWindow(display.renderSize(), "Godollo", display.fullscreen, hidden);
        if (!window) throw std::runtime_error("Cannot create OpenGL 3.3 window");
        return window;
    } catch (...) {
        glfwTerminate();
        throw;
    }
}
} // namespace multiplayer
