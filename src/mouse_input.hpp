#pragma once

#include <GLFW/glfw3.h>

namespace viewer {
// Raw motion affects captured mouse look only; menus retain normal cursor input.
// Unsupported platforms keep GLFW's default mouse motion.
inline void enableRawMouseMotion(GLFWwindow* window) {
    if (glfwRawMouseMotionSupported())
        glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
}
// Freehand keeps gameplay controls active with a normal desktop-speed pointer.
inline void syncGameplayCursor(GLFWwindow* window, bool captured, bool freehand, bool& firstMouse) {
    const int mode = captured && !freehand ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL;
    if (glfwGetInputMode(window, GLFW_CURSOR) == mode) return;
    firstMouse = true;
    glfwSetInputMode(window, GLFW_CURSOR, mode);
}
} // namespace viewer
