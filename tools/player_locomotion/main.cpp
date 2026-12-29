#include "collision_world.hpp"
#include "course.hpp"
#include "display.hpp"
#include "debug_overlay.hpp"
#include "fps_controller.hpp"
#include "window_mode.hpp"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
enum class Replay { none, course, directions, curves, transitions, diagonals, interruptions, turns, stairs, stops, stances, vault, traversal, ledge, terrain, carry };

struct Options {
    std::filesystem::path model, key;
    int frames = 0;
    Replay replay = Replay::none;
    viewer::PlayerLocomotion::Selection selection = viewer::PlayerLocomotion::Selection::matched;
    std::optional<viewer::PlayerOutfit> outfit;
    bool contacts = true, record = false, debug = false, portrait = false;
};

Options parse(int argc, char** argv) {
    Options result;
    for (int i = 1; i < argc; ++i) {
        const std::string option = argv[i];
        if (option == "--mannequin" && i + 2 < argc) {
            result.model = argv[++i];
            result.key = argv[++i];
        } else if (option == "--gloves") result.outfit = viewer::parsePlayerOutfit("work");
        else if (option == "--outfit" && i + 1 < argc) result.outfit = viewer::parsePlayerOutfit(argv[++i]);
        else if (option == "--portrait") result.portrait = true;
        else if (option == "--replay") result.replay = Replay::course;
        else if (option == "--directions") result.replay = Replay::directions;
        else if (option == "--curves") result.replay = Replay::curves;
        else if (option == "--transitions") result.replay = Replay::transitions;
        else if (option == "--diagonals") result.replay = Replay::diagonals;
        else if (option == "--interruptions") result.replay = Replay::interruptions;
        else if (option == "--turns") result.replay = Replay::turns;
        else if (option == "--stairs") result.replay = Replay::stairs;
        else if (option == "--stops") result.replay = Replay::stops;
        else if (option == "--stances") result.replay = Replay::stances;
        else if (option == "--vault") result.replay = Replay::vault;
        else if (option == "--carry") result.replay = Replay::carry;
        else if (option == "--terrain") result.replay = Replay::terrain;
        else if (option == "--ledge") result.replay = Replay::ledge;
        else if (option == "--traversal") result.replay = Replay::traversal;
        else if (option == "--debug") result.debug = true;
        else if (option == "--no-contacts") result.contacts = false;
        else if (option == "--blend-only") result.selection = viewer::PlayerLocomotion::Selection::blended;
        else if (option == "--no-inertia") result.selection = viewer::PlayerLocomotion::Selection::matchedWithoutInertia;
        else if (option == "--record" && i + 1 < argc) {
            result.frames = std::stoi(argv[++i]);
            if (result.frames <= 0) throw std::invalid_argument("Expected a positive frame count");
            result.record = true;
            if (result.replay == Replay::none) result.replay = Replay::course;
        } else throw std::invalid_argument("Usage: player_locomotion_demo [--mannequin FILE.gdr KEY] [--gloves|--outfit ITEM,...] "
                                           "[--portrait] [--debug] [--no-contacts] [--blend-only|--no-inertia] [--replay|--directions|--curves|"
                                           "--transitions|--diagonals|--interruptions|--turns|--stairs|--stops|--stances|--vault|--traversal|--ledge|--terrain|--carry] [--record FRAMES]");
    }
    return result;
}

struct Controls {
    Replay replay = Replay::none;
    bool debug = false, paused = false, step = false;
    bool reset = true, contacts = true, toggleProne = false;
    float yaw = -90, pitch = 0, reach = 0, orbit = 0, elevation = 18, distance = 4;
    double mouseX = 0, mouseY = 0;
};
Controls& controls(GLFWwindow* window) {
    return *static_cast<Controls*>(glfwGetWindowUserPointer(window));
}
void key(GLFWwindow* window, int button, int, int action, int) {
    if (action != GLFW_PRESS) return;
    auto& c = controls(window);
    if (button == GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(window, GLFW_TRUE);
    if (button == GLFW_KEY_F3) c.debug = !c.debug;
    if (button == GLFW_KEY_F4) c.paused = !c.paused;
    if (button == GLFW_KEY_F5) c.step = c.paused = true;
    if (button == GLFW_KEY_F) c.contacts = !c.contacts;
    if (button == GLFW_KEY_C && c.replay == Replay::none) c.toggleProne = true;
    Replay mode;
    switch (button) {
        case GLFW_KEY_R: mode = Replay::none; break;
        case GLFW_KEY_P: mode = Replay::course; break;
        case GLFW_KEY_T: mode = Replay::directions; break;
        case GLFW_KEY_Y: mode = Replay::curves; break;
        case GLFW_KEY_U: mode = Replay::transitions; break;
        case GLFW_KEY_K: mode = Replay::diagonals; break;
        case GLFW_KEY_I: mode = Replay::interruptions; break;
        case GLFW_KEY_O: mode = Replay::turns; break;
        case GLFW_KEY_J: mode = Replay::stairs; break;
        case GLFW_KEY_M: mode = Replay::stops; break;
        case GLFW_KEY_V: mode = Replay::stances; break;
        case GLFW_KEY_B: mode = Replay::vault; break;
        case GLFW_KEY_Z: mode = Replay::carry; break;
        case GLFW_KEY_H: mode = Replay::terrain; break;
        case GLFW_KEY_L: mode = Replay::ledge; break;
        case GLFW_KEY_N: mode = Replay::traversal; break;
        default: return;
    }
    c.replay = c.replay == mode ? Replay::none : mode;
    c.reset = true;
}
void mouse(GLFWwindow* window, double x, double y) {
    auto& c = controls(window);
    const bool orbit = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT);
    if (orbit || (!c.paused && glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT))) {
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
viewer::FPSInput inputFor(GLFWwindow* window, Controls& c, float dt, float time) {
    viewer::FPSInput input;
    if (c.replay == Replay::directions) return locomotion::directionReplay(time);
    if (c.replay == Replay::curves) return locomotion::curveReplay(time);
    if (c.replay == Replay::transitions) return locomotion::transitionReplay(time);
    if (c.replay == Replay::diagonals) return locomotion::diagonalReplay(time);
    if (c.replay == Replay::interruptions) return locomotion::interruptionReplay(time);
    if (c.replay == Replay::turns) return locomotion::turnReplay(time);
    if (c.replay == Replay::stairs) return locomotion::stairReplay(time);
    if (c.replay == Replay::stops) return locomotion::stopReplay(time);
    if (c.replay == Replay::carry) return locomotion::carryReplay(time);
    if (c.replay == Replay::terrain) return locomotion::terrainReplay(time);
    if (c.replay == Replay::ledge) return locomotion::ledgeReplay(time);
    if (c.replay == Replay::traversal) return locomotion::traversalReplay(time);
    if (c.replay == Replay::vault) {
        // Feed ordinary inputs through the controller, including both jump presses.
        if (time >= .3f && time < 4.7f) input.forward = 1;
        input.jump = (time >= 1.32f && time < 1.42f) || (time >= 2.98f && time < 3.08f);
        return input;
    }
    if (c.replay == Replay::stances) {
        input.crouch = time >= .65f && time < 10.f;
        input.toggleProne = (time < 4.f && time + dt >= 4.f) || (time < 8.5f && time + dt >= 8.5f);
        if ((time >= 1.15f && time < 3.25f) || (time >= 4.85f && time < 7.3f)) input.forward = 1;
        if (time >= 7.3f && time < 8.15f) input.right = -1;
        if (time >= 9.2f && time < 9.7f) input.lean = 1;
        input.yawDegrees += 65.f * glm::smoothstep(6.6f, 7.8f, time);
        return input;
    }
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
    c.pitch = std::clamp(c.pitch + dt * 65.f * (held(GLFW_KEY_UP) - held(GLFW_KEY_DOWN)), -75.f, 75.f);
    c.reach = std::clamp(c.reach + (held(GLFW_KEY_G) ? 1.f : -1.f) * dt / .18f, 0.f, 1.f);
    const float scale = held(GLFW_KEY_LEFT_ALT) ? .32f : 1.f;
    input.crouch = held(GLFW_KEY_LEFT_CONTROL);
    input.toggleProne = c.toggleProne;
    c.toggleProne = false;
    input.lean = float(held(GLFW_KEY_E) - held(GLFW_KEY_Q));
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
    viewer::PlayerLocomotion motion(clips, options.selection);
    const viewer::PlayerGround ground(world, &locomotion::stairs());
    const auto body = options.outfit ? locomotion::dressedPlayer(options.model, options.key, *options.outfit) :
                                       locomotion::mannequin(options.model, options.key);
    locomotion::Display display(locomotion::course(true), body);
    std::optional<locomotion::DebugOverlay> overlay;
    Controls c;
    if (options.outfit || options.portrait) {
        const bool includeHat = options.outfit && options.outfit->hat && !options.portrait;
        c.distance = includeHat ? 3.18f : 2.85f;
        c.elevation = 6;
    }
    c.debug = options.debug;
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
        const float realTime = options.record ? 1.f / 60 : float(std::min(now - previous, .08));
        const float dt = c.paused ? (c.step ? tick : 0.f) : realTime;
        c.step = false;
        previous = now;
        const bool vault = c.replay == Replay::vault;
        const bool traversal = c.replay == Replay::traversal;
        if (c.reset || (dt > 0 && c.replay != Replay::none && elapsed >= (traversal ? 6.f : vault ? 5.5f : 12.f))) {
            const bool directions = c.replay == Replay::directions;
            const float start = c.replay == Replay::stances ? 8.f : directions ? 12.f : 2.45f;
            glm::vec3 spawn{0, 1.7f, start};
            if (c.replay == Replay::stops) spawn = locomotion::stopSpawn;
            if (c.replay == Replay::curves) spawn = locomotion::curveSpawn;
            if (c.replay == Replay::transitions) spawn = locomotion::transitionSpawn;
            if (c.replay == Replay::diagonals) spawn = locomotion::diagonalSpawn;
            if (c.replay == Replay::interruptions) spawn = locomotion::interruptionSpawn;
            if (c.replay == Replay::turns) spawn = {0, 1.7f, 12};
            if (c.replay == Replay::stairs) spawn = locomotion::stairSpawn;
            if (vault) spawn = {locomotion::vaultLane, 1.7f, 3.2f};
            if (c.replay == Replay::carry) spawn = locomotion::carrySpawn;
            if (c.replay == Replay::terrain) spawn = locomotion::terrainSpawn;
            if (c.replay == Replay::ledge) spawn = locomotion::ledgeSpawn;
            if (traversal) spawn = {locomotion::climbLane, 1.7f, 4.2f};
            if (!player.spawn(spawn, world))
                throw std::runtime_error("Spawn failed");
            motion.reset(player.movementState(), ground);
            c.reset = false;
            c.toggleProne = false;
            c.yaw = -90;
            c.pitch = c.reach = 0;
            c.orbit = c.replay == Replay::carry ? -115.f : c.replay == Replay::terrain ? -100.f :
                c.replay == Replay::stairs ? -73.f : c.replay == Replay::turns || c.replay == Replay::diagonals ? -151.f :
                c.replay == Replay::interruptions ? -112.f : c.replay == Replay::transitions ? -120.f :
                directions || c.replay == Replay::curves ? -165.f : c.replay == Replay::stops ? -108.f :
                c.replay == Replay::ledge ? -78.f : vault || traversal ? -94.f : c.replay == Replay::stances ? -110.f :
                options.portrait ? -135.f : options.outfit ? -160.f : c.replay == Replay::course ? -57.f : -18.f;
            focusY = .9f;
            elapsed = accumulated = 0;
        }
        accumulated += dt;
        while (accumulated >= tick) {
            player.update(tick, inputFor(window, c, tick, elapsed), world);
            motion.update(tick, player.movementState(), ground);
            elapsed += tick;
            accumulated -= tick;
        }
        glm::ivec2 size;
        glfwGetFramebufferSize(window, &size.x, &size.y);
        if (size.x <= 0 || size.y <= 0) { glfwWaitEvents(); continue; }
        const auto state = player.movementState();
        focusY = glm::mix(focusY, player.feet().y + .5f * player.bodyHeight(), 1.f - std::exp(-12.f * dt));
        const float body = glm::radians(state.bodyYawDegrees);
        const auto offsetBehind = .55f * std::max(0.f, state.posture - 1.f);
        // Leave room for the 360 ms path when sprinting toward the camera.
        const float inspect = c.debug ? 1.f - std::min(state.posture, 1.f) : 0.f;
        glm::vec3 focus{player.feet().x - std::cos(body) * offsetBehind, focusY - .42f * inspect,
                        player.feet().z - std::sin(body) * offsetBehind};
        // Keep the eye on the approach side until the player clears the high lip.
        const float pan = c.replay == Replay::carry ? -98.f * glm::smoothstep(2.f, 8.5f, elapsed) :
            c.replay == Replay::terrain ? 76.f * (glm::smoothstep(1.7f, 3.8f, elapsed) -
                glm::smoothstep(4.1f, 5.85f, elapsed)) :
            traversal ? 24.f * glm::smoothstep(1.7f, 3.4f, elapsed) - 48.f * glm::smoothstep(3.8f, 5.9f, elapsed) :
            vault ? -37.f * glm::smoothstep(1.9f, 3.4f, elapsed) :
            c.replay == Replay::stops ? 32.f * glm::smoothstep(6.7f, 9.8f, elapsed) :
            c.replay == Replay::interruptions ? -48.f * (glm::smoothstep(2.7f, 3.2f, elapsed) -
                glm::smoothstep(5.5f, 6.f, elapsed) + glm::smoothstep(8.65f, 9.f, elapsed)) :
            c.replay == Replay::transitions ? -50.f * (glm::smoothstep(1.6f, 2.15f, elapsed) -
                glm::smoothstep(3.26f, 3.8f, elapsed) + glm::smoothstep(5.3f, 5.9f, elapsed)) :
            c.replay == Replay::directions ? 72.f * (glm::smoothstep(3.9f, 6.2f, elapsed) -
                glm::smoothstep(9.8f, 11.9f, elapsed)) : 0;
        const float angle = glm::radians(c.yaw + c.orbit + pan), elevation = glm::radians(c.elevation);
        const auto offset = glm::vec3(-std::cos(angle) * std::cos(elevation), std::sin(elevation),
                                      -std::sin(angle) * std::cos(elevation));
        const float zoom = state.vault ? 0.f : .9f * std::min(state.posture, 1.f);
        viewer::PlayerUpperBody upper;
        const float viewYaw = c.replay == Replay::none ? c.yaw : state.bodyYawDegrees;
        upper.yawOffset = std::remainder(viewYaw - motion.pose().torsoYaw, 360.f);
        upper.pitch = c.pitch;
        upper.reach = c.reach;
        upper.lean = viewer::playerLeanTransform(player.eyePosition() - player.leanOffset(),
                                                player.eyeHeight(), state.bodyYawDegrees, state.lean);
        if (c.replay == Replay::stances) {
            const auto pulse = [elapsed](float start, float stop) {
                return glm::smoothstep(start, start + .28f, elapsed) - glm::smoothstep(stop - .28f, stop, elapsed);
            };
            upper.reach = pulse(1.7f, 3.2f) + pulse(10.3f, 11.8f);
            upper.yawOffset += 44 * pulse(3.2f, 4.f) - 46 * pulse(10.6f, 11.75f);
            upper.pitch = 19 * pulse(1.9f, 3.2f) + 22 * pulse(5.f, 6.7f) - 18 * pulse(10.4f, 11.8f);
        }
        std::optional<locomotion::Parcel> parcel;
        if (c.replay == Replay::carry) parcel = locomotion::carryTargets(elapsed, state.feet, upper);
        const auto joints = viewer::playerSkinMatrices(motion.pose(), upper);
        if (options.portrait)
            focus = glm::vec3(joints[viewer::playerRig::head] * glm::vec4(0, 1.70f, .066f, 1));
        const float distance = options.portrait ? .27f * c.distance : c.distance + 1.9f * inspect - zoom;
        auto eye = focus + distance * offset;
        if (const auto hit = world.staticSurface(focus, eye)) eye = hit->point - .08f * offset;
        const auto vp = display.draw(motion.pose(), joints, eye, focus, size, c.contacts, parcel ? &*parcel : nullptr);
        if (c.debug) {
            if (!overlay) overlay.emplace();
            overlay->draw(motion, state, vp, size, c.paused);
            if (const auto error = glGetError())
                throw std::runtime_error("Debug overlay OpenGL error " + std::to_string(error));
        }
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
    const char* title = "Player locomotion   |   F3 debug   F4 pause   F5 step   WASD move   Shift run   Alt slow   Space jump   Ctrl crouch   C prone   "
                        "Q/E lean   G reach   F contacts   P course   T directions   Y curves   U transitions   K diagonals   I interruptions   "
                        "O turns   J stairs   M stops   V stances   B vault   N traversal   L ledge   H terrain   Z carry   R reset";
    auto* window = viewer::createApplicationWindow({1280, 720}, title, viewer::WindowMode::Windowed, options.record);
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
