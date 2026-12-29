#include "viewer.hpp"
#include "renderer.hpp"
#include "camera_rig.hpp"
#include "mouse_input.hpp"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>

namespace viewer::vulkan {
namespace {
struct Controls {
    CameraRig& rig;
    bool captured = false, first = true, prone = false, minimized = false;
    double x = 0, y = 0;
};
Controls& controls(GLFWwindow* window) {
    return *static_cast<Controls*>(glfwGetWindowUserPointer(window));
}
void captureMouse(GLFWwindow* window, bool capture) {
    auto& input = controls(window);
    input.captured = capture;
    input.first = true;
    glfwSetInputMode(window, GLFW_CURSOR, capture ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
}
void key(GLFWwindow* window, int key, int, int action, int) {
    if (action != GLFW_PRESS) return;
    auto& input = controls(window);
    switch (key) {
    case GLFW_KEY_ESCAPE: glfwSetWindowShouldClose(window, GLFW_TRUE); break;
    case GLFW_KEY_TAB: captureMouse(window, !input.captured); break;
    case GLFW_KEY_F8: input.rig.enterFreeFly(); break;
    case GLFW_KEY_F9: input.rig.enterWalking(); break;
    case GLFW_KEY_C: input.prone = true; break;
    case GLFW_KEY_END: {
        int w, h;
        glfwGetFramebufferSize(window, &w, &h);
        if (w && h) input.rig.frame(float(w)/h);
        break;
    }
    }
}
} // namespace

int run(GLFWwindow* window, CameraRig& rig, const Model& model, const TreeLayer* trees,
        const ForestLayer* forests, const Options& options) {
    std::cout << "Experimental Vulkan scenery viewer. Gameplay, HUD and weather are disabled.\n";
    Renderer renderer(window, model, trees, forests, options);
    Controls input{rig};
    glfwSetWindowUserPointer(window, &input);
    glfwSetKeyCallback(window, key);
    glfwSetCursorPosCallback(window, [](GLFWwindow* w, double x, double y) {
        auto& i = controls(w);
        if (i.captured && !i.first) i.rig.camera().look(float(x-i.x),float(i.y-y));
        i.x = x; i.y = y; i.first = false;
    });
    glfwSetWindowFocusCallback(window, [](GLFWwindow* w, int) { controls(w).first = true; });
    input.minimized = glfwGetWindowAttrib(window, GLFW_ICONIFIED) != 0;
    glfwSetWindowIconifyCallback(window, [](GLFWwindow* w, int minimized) { controls(w).minimized = minimized != 0; });
    glfwSetScrollCallback(window, [](GLFWwindow* w, double, double delta) {
        controls(w).rig.camera().adjustSpeed(std::pow(1.2f, float(delta)));
    });
    glfwSetMouseButtonCallback(window, [](GLFWwindow* w, int button, int action, int) {
        if (button == GLFW_MOUSE_BUTTON_RIGHT && action == GLFW_PRESS) controls(w).rig.camera().cycleViewMode();
    });
    if (!options.hidden) {
        captureMouse(window, true);
        enableRawMouseMotion(window);
    }
    std::cout << "WASD move, Q/E down/up, mouse look, wheel speed, right click zoom, "
                 "F8 fly, F9 walk, End frame, Tab cursor, Escape quit\n";
    using Clock = std::chrono::steady_clock;
    auto previous = Clock::now(), start = previous;
    const int warmup = options.frames >= 60 ? 30 : 0;
    int frames = 0;
    while (!glfwWindowShouldClose(window) && (!options.frames || frames < options.frames)) {
        glfwPollEvents();
        if (glfwWindowShouldClose(window)) break;
        int w, h;
        glfwGetFramebufferSize(window, &w, &h);
        const auto now = Clock::now();
        const float dt = options.fixedStep ? 1.f/60.f : std::min(.1f, std::chrono::duration<float>(now-previous).count());
        previous = now;
        auto held = [&](int k) { return glfwGetKey(window,k) == GLFW_PRESS; };
        rig.update(dt, held(GLFW_KEY_W)-held(GLFW_KEY_S), held(GLFW_KEY_D)-held(GLFW_KEY_A),
                   held(GLFW_KEY_E)-held(GLFW_KEY_Q), held(GLFW_KEY_LEFT_SHIFT)||held(GLFW_KEY_RIGHT_SHIFT),
                   held(GLFW_KEY_SPACE), held(GLFW_KEY_LEFT_CONTROL)||held(GLFW_KEY_RIGHT_CONTROL), input.prone);
        input.prone = false;
        if (input.minimized || w <= 0 || h <= 0) {
            glfwWaitEventsTimeout(1.0 / 60);
            continue;
        }
        const bool capture = !options.screenshot.empty() && frames+1 == options.frames;
        if (!renderer.draw(rig.camera(), capture)) continue;
        ++frames;
        if (options.profile && frames == warmup) {
            renderer.finish();
            start = Clock::now();
        }
    }
    renderer.finish();
    if (options.profile && frames > warmup) {
        const double ms = std::chrono::duration<double, std::milli>(Clock::now()-start).count();
        std::cout << "Vulkan wall time including presentation: " << ms/(frames-warmup)
                  << " ms/frame over " << frames-warmup << " frames\n";
    }
    std::cout << "Rendered " << frames << " Vulkan frames successfully\n";
    return 0;
}
} // namespace viewer::vulkan
