#include "window.hpp"
#include "../scene.hpp"
#include "window_mode.hpp"
#include <GLFW/glfw3.h>
#include <stdexcept>

namespace multiplayer {
GLFWwindow* createClientWindow(const Options& options) {
    if (!glfwInit()) throw std::runtime_error("Cannot initialize GLFW; --headless is available for network checks");
    try {
        const auto& graphics = options.graphics;
        return viewer::createOpenGLWindow(graphics.renderSize(), "Godollo", graphics.windowMode, options.hidden,
                                          options.openGLOverride.value_or(graphics.openGLVersion));
    } catch (...) {
        glfwTerminate();
        throw;
    }
}
} // namespace multiplayer
