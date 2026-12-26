#pragma once

#include <GLFW/glfw3.h>

namespace viewer {
// Raw motion affects captured mouse look only; menus retain normal cursor input.
// Unsupported platforms keep GLFW's default mouse motion.
inline void enableRawMouseMotion(GLFWwindow* window) {
    if (glfwRawMouseMotionSupported())
        glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
}
// Hidden keeps desktop-speed absolute motion while the HUD draws the hand.
// Return true when the caller must also center its interaction ray and HUD.
inline bool syncGameplayCursor(GLFWwindow* window, bool captured, bool hand, bool& firstMouse, bool center = false) {
    const int mode = hand ? GLFW_CURSOR_HIDDEN : captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL;
    if (glfwGetInputMode(window, GLFW_CURSOR) != mode) {
        firstMouse = true;
        glfwSetInputMode(window, GLFW_CURSOR, mode);
        center |= hand;
    }
    if (!center) return false;
    int width, height;
    glfwGetWindowSize(window, &width, &height);
    firstMouse = true;
    glfwSetCursorPos(window, width * .5, height * .5);
    return true;
}
// X11 can deliver GLFW's restored pre-capture position after the center warp,
// then suppress the warp event itself. Sample the live pointer on that first move.
inline void resolveFirstPointerMove(GLFWwindow* window, double& x, double& y) {
    if (glfwGetWindowAttrib(window, GLFW_FOCUSED)) glfwGetCursorPos(window, &x, &y);
}
} // namespace viewer
