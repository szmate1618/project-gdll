#pragma once

#include <glm/vec2.hpp>

struct GLFWwindow;
namespace viewer {
// GLFW must already be initialized. Fullscreen is an undecorated desktop-sized
// window on Linux and Windows; it never takes ownership of the monitor.
GLFWwindow* createApplicationWindow(glm::ivec2 size, const char* title, bool fullscreen, bool hidden);
void enterWindowedFullscreen(GLFWwindow* window);
}
