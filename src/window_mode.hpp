#pragma once

#include <glm/vec2.hpp>

struct GLFWwindow;
namespace viewer {
// GLFW must already be initialized. The fullscreen preference maximizes a normal
// decorated window on Linux and Windows, keeping the title bar and controls.
GLFWwindow* createApplicationWindow(glm::ivec2 size, const char* title, bool fullscreen, bool hidden);
void maximizeApplicationWindow(GLFWwindow* window);
}
