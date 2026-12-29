#pragma once

#include "opengl_version.hpp"
#include <array>
#include <glm/vec2.hpp>
#include <string_view>

struct GLFWwindow;
namespace viewer {
enum class WindowMode { Windowed, Maximized, Fullscreen };
inline constexpr std::array<std::string_view, 3> windowModeNames{"windowed", "maximized", "fullscreen"};

// GLFW must already be initialized. Hidden windows never own a monitor.
GLFWwindow* createApplicationWindow(glm::ivec2 size, const char* title, WindowMode mode, bool hidden);
// Auto requests the 3.3 minimum and selects shaders from the returned context.
// An explicit 4.3 request retries with 3.3 if necessary.
GLFWwindow* createOpenGLWindow(glm::ivec2 size, const char* title, WindowMode mode, bool hidden, OpenGLVersion version);

// Coordinates and dimensions are GLFW screen units, independent of the 3D target.
class WindowModeController {
public:
    WindowModeController(GLFWwindow* window, WindowMode startupMode, glm::ivec2 startupSize);
    WindowMode mode() const { return mode_; }
    void setMode(WindowMode mode);
private:
    GLFWwindow* window_;
    WindowMode mode_;
    glm::ivec2 position_{}, size_;
};
}
