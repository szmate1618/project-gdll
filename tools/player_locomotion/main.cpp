#include "collision_world.hpp"
#include "course.hpp"
#include "display.hpp"
#include "fps_controller.hpp"
#include "window_mode.hpp"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
enum class Replay { none, course, directions };

struct Options {
    std::filesystem::path model, key;
    int frames = 0;
    Replay replay = Replay::none;
    bool contacts = true, record = false;
};

Options parse(int argc, char** argv) {
    Options result;
    for (int i = 1; i < argc; ++i) {
        const std::string option = argv[i];
        if (option == "--mannequin" && i + 2 < argc) {
            result.model = argv[++i];
            result.key = argv[++i];
        } else if (option == "--replay") result.replay = Replay::course;
        else if (option == "--directions") result.replay = Replay::directions;
        else if (option == "--no-contacts") result.contacts = false;
        else if (option == "--record" && i + 1 < argc) {
            result.frames = std::stoi(argv[++i]);
            if (result.frames <= 0) throw std::invalid_argument("Expected a positive frame count");
            result.record = true;
            if (result.replay == Replay::none) result.replay = Replay::course;
        } else throw std::invalid_argument("Usage: player_locomotion_demo [--mannequin FILE.gdr KEY] "
                                           "[--no-contacts] [--replay|--directions] [--record FRAMES]");
    }
    return result;
}

struct Controls {
    Replay replay = Replay::none;
    bool reset = true, contacts = true;
    float yaw = -90, orbit = 0, elevation = 18, distance = 4;
    double mouseX = 0, mouseY = 0;
};
Controls& controls(GLFWwindow* window) {
    return *static_cast<Controls*>(glfwGetWindowUserPointer(window));
}
void key(GLFWwindow* window, int button, int, int action, int) {
    if (action != GLFW_PRESS) return;
    auto& c = controls(window);
    if (button == GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(window, GLFW_TRUE);
    if (button == GLFW_KEY_F) c.contacts = !c.contacts;
    if (button == GLFW_KEY_R || button == GLFW_KEY_P || button == GLFW_KEY_T) {
        const auto mode = button == GLFW_KEY_T ? Replay::directions : Replay::course;
        c.replay = button == GLFW_KEY_R || c.replay == mode ? Replay::none : mode;
        c.reset = true;
    }
}
void mouse(GLFWwindow* window, double x, double y) {
    auto& c = controls(window);
    const bool orbit = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT);
    if (orbit || glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT)) {
        (orbit ? c.orbit : c.yaw) += .28f * float(x - c.mouseX);
        c.elevation = std::clamp(c.elevation + .24f * float(y - c.mouseY), 3.f, 78.f);
    }
    c.mouseX = x;
    c.mouseY = y;
}
void scroll(GLFWwindow* window, double, double delta) {
    auto& c = controls(window);
    c.distance = std::clamp(c.distance - .35f * float(delta), 1.8f, 9.f);
}
viewer::FPSInput directionReplay(float time) {
    // Keep facing the steps through the shuffle and backpedal. Reverse
    // into a curving run, brake, then turn around on the spot.
    viewer::FPSInput input;
    if (time < .3f) return input;
    if (time < 1.8f) input.right = -.36f;
    else if (time < 3.35f) input.right = 1.f;
    else if (time < 4.85f) input.forward = input.right = -.55f;
    else if (time < 6.3f) input.forward = -.68f;
    else if (time < 9.55f) {
        input.forward = 1.f;
        input.run = time > 8.85f;
    }
    if (time < 10.1f) input.yawDegrees += 165.f * glm::smoothstep(7.4f, 9.5f, time);
    return input;
}

viewer::FPSInput inputFor(GLFWwindow* window, Controls& c, float dt, float time) {
    viewer::FPSInput input;
    if (c.replay == Replay::directions) return directionReplay(time);
    if (c.replay == Replay::course) {
        // A short tap, two quarter turns, stairs, jog, sprint, stop and jump.
        const float turn = glm::smoothstep(1.3f, 1.9f, time) - glm::smoothstep(2.5f, 3.1f, time);
        input.yawDegrees = -90 + 90 * turn;
        if (time >= .45f && time < .55f) input.forward = 1;
        if (time >= 3.75f && time < 8.65f) input.forward = .32f;
        if (time >= 8.65f && time < 10.4f) {
            input.forward = 1;
            input.run = time >= 9.35f;
        }
        input.jump = time >= 10.75f && time < 10.85f;
        return input;
    }
    auto held = [&](int k) { return glfwGetKey(window, k) == GLFW_PRESS; };
    c.yaw += dt * 120.f * (held(GLFW_KEY_RIGHT) - held(GLFW_KEY_LEFT));
    const float scale = held(GLFW_KEY_LEFT_CONTROL) ? .32f : 1.f;
    input.forward = scale * (held(GLFW_KEY_W) - held(GLFW_KEY_S));
    input.right = scale * (held(GLFW_KEY_D) - held(GLFW_KEY_A));
    input.run = held(GLFW_KEY_LEFT_SHIFT);
    input.jump = held(GLFW_KEY_SPACE);
    input.yawDegrees = c.yaw;
    return input;
}

// Stream a sequence of PPM frames to stdout for reproducible visual checks.
void capture(glm::ivec2 size) {
    std::vector<char> image(3 * size.x * size.y);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, size.x, size.y, GL_RGB, GL_UNSIGNED_BYTE, image.data());
    std::cout << "P6\n" << size.x << " " << size.y << "\n255\n";
    for (int y = size.y - 1; y >= 0; --y)
        std::cout.write(image.data() + 3 * y * size.x, 3 * size.x);
    if (!std::cout || glGetError()) throw std::runtime_error("Could not capture frame");
}

void run(GLFWwindow* window, const Options& options) {
    const auto model = locomotion::course();
    const viewer::CollisionWorld world(model);
    viewer::FPSController player;
    const viewer::PlayerGaits clips(VIEWER_PLAYER_GAITS);
    viewer::PlayerLocomotion motion(clips);
    locomotion::Display display(model, locomotion::mannequin(options.model, options.key));
    Controls c;
    c.replay = options.replay;
    c.contacts = options.contacts;
    glfwSetWindowUserPointer(window, &c);
    glfwSetKeyCallback(window, key);
    glfwSetCursorPosCallback(window, mouse);
    glfwSetScrollCallback(window, scroll);
    double previous = glfwGetTime(), accumulated = 0;
    float elapsed = 0, focusY = .9f;
    const float tick = player.config().fixedDt;
    for (int frame = 0; !glfwWindowShouldClose(window) && (!options.record || frame < options.frames); ++frame) {
        glfwPollEvents();
        const double now = glfwGetTime();
        const float dt = options.record ? 1.f / 60 : float(std::min(now - previous, .08));
        previous = now;
        if (c.reset || (c.replay != Replay::none && elapsed >= 12.f)) {
            const bool directions = c.replay == Replay::directions;
            if (!player.spawn({0, 1.7f, directions ? 4.25f : 2.45f}, world))
                throw std::runtime_error("Spawn failed");
            motion.reset(player.movementState(), world);
            c.reset = false;
            c.yaw = -90;
            c.orbit = c.replay == Replay::course ? -57.f : -18.f;
            focusY = .9f;
            elapsed = accumulated = 0;
        }
        accumulated += dt;
        while (accumulated >= tick) {
            player.update(tick, inputFor(window, c, tick, elapsed), world);
            motion.update(tick, player.movementState(), world);
            elapsed += tick;
            accumulated -= tick;
        }
        glm::ivec2 size;
        glfwGetFramebufferSize(window, &size.x, &size.y);
        if (size.x <= 0 || size.y <= 0) { glfwWaitEvents(); continue; }
        focusY = glm::mix(focusY, player.feet().y + .9f, 1.f - std::exp(-12.f * dt));
        const glm::vec3 focus{player.feet().x, focusY, player.feet().z};
        const float pan = c.replay == Replay::directions ? -42.f * glm::smoothstep(3.f, 6.f, elapsed) : 0;
        const float angle = glm::radians(c.yaw + c.orbit + pan), elevation = glm::radians(c.elevation);
        const auto offset = glm::vec3(-std::cos(angle) * std::cos(elevation), std::sin(elevation),
                                      -std::sin(angle) * std::cos(elevation));
        auto eye = focus + c.distance * offset;
        if (const auto hit = world.staticSurface(focus, eye)) eye = hit->point - .08f * offset;
        display.draw(motion.pose(), eye, focus, size, c.contacts);
        if (options.record) capture(size);
        glfwSwapBuffers(window);
    }
}
} // namespace

int main(int argc, char** argv) try {
    const auto options = parse(argc, argv);
    glfwSetErrorCallback([](int, const char* message) { std::cerr << message << '\n'; });
    if (!glfwInit()) throw std::runtime_error("Cannot initialize GLFW");
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 4);
    const char* title = "Player locomotion   |   WASD move   Shift run   Ctrl slow   Space jump   "
                        "Left drag turn   Right drag orbit   F contacts   P course   T directions   R reset";
    auto* window = viewer::createApplicationWindow({1280, 720}, title, false, options.record);
    if (!window) throw std::runtime_error("Cannot create OpenGL window");
    glfwMakeContextCurrent(window);
    viewer::initializeOpenGL();
    glfwSwapInterval(options.record ? 0 : 1);
    std::cerr << "OpenGL: " << glGetString(GL_RENDERER) << '\n';
    run(window, options);
    glfwDestroyWindow(window);
    glfwTerminate();
} catch (const std::exception& e) {
    glfwTerminate();
    std::cerr << e.what() << '\n';
    return 1;
}
