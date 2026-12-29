#pragma once
struct GLFWwindow;

namespace multiplayer {
struct Options;
// Initializes GLFW and makes the window's GL context current. The owner destroys the
// window and terminates GLFW after its GL resources have been released.
GLFWwindow* createClientWindow(const Options& options);
} // namespace multiplayer
