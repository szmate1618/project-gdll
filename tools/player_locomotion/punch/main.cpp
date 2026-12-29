#include "motion.hpp"
#include "debug_overlay.hpp"
#include "fps_controller.hpp"
#include "shader_program.hpp"
#include "collision_world.hpp"
#include "mannequin.hpp"
#include "window_mode.hpp"
#include <GLFW/glfw3.h>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace punch;
constexpr const char* names[] = {"Straight", "Side arc", "Rising"};
using namespace viewer;
using namespace locomotion;
using glm::mat4;
using glm::vec2;
using glm::vec3;
using glm::vec4;
using V = locomotion::Vertex;
using UI = locomotion::DebugOverlay;
constexpr vec3 glove[2] = {{.045f, .61f, .63f}, {.98f, .344f, .13f}};
constexpr vec3 graphite{.1f, .17f, .23f};
constexpr vec4 tones[2] = {{.24f, .90f, .83f, 1}, {1, .57f, .32f, 1}};
float sumWeights(const V& v, std::initializer_list<int> indices) {
    float total = 0;
    for (int j = 0; j < 4; j++)
        for (int n : indices)
            if (int(v.joints[j]) == n) total += v.weights[j];
    return total;
}
void mitt(Mesh& mesh, int hand) {
    playerRig::Side limb(hand);
    const auto bind = limb.palmFrame();
    const auto vertex = [&](vec3 p, vec3 color) {
        mesh.push_back({limb.wrist + bind * p, color, vec4(limb.hand, 0, 0, 0)});
    };
    auto rings = [&](vec3 offset, std::vector<vec3> sizes, vec3 color) {
        for (std::size_t k = 1; k < sizes.size(); k++) {
            const auto v = [&](int i, int j) {
                const float a = glm::two_pi<float>() * i / 12;
                const auto radii = sizes[j];
                return offset + vec3(radii.y * std::cos(a), radii.x, radii.z * std::sin(a));
            };
            for (int i = 0; i < 12; i++) {
                for (auto p : {v(i, k - 1), v(i, k), v(i + 1, k - 1), v(i + 1, k - 1), v(i, k), v(i + 1, k)})
                    vertex(p, color);
            }
        }
    };
    rings({}, {{-.068f, 0, 0}, {-.056f, .048f, .047f}, {.025f, .056f, .052f}, {.033f, .046f, .046f}}, graphite);
    rings({}, {{-.046f, .051f, .050f}, {-.034f, .052f, .051f}}, glove[hand]);
    rings({},
          {{.016f, .040f, .041f},
           {.054f, .062f, .054f},
           {.104f, .066f, .055f},
           {.143f, .053f, .046f},
           {.157f, .031f, .033f},
           {.163f, 0, 0}},
          glove[hand]);
    rings({.019f, 0, .042f}, {{.013f, 0, 0}, {.051f, .028f, .023f}, {.087f, .027f, .022f}, {.109f, 0, 0}},
          .85f * glove[hand]);
}
struct Geometry {
    GLuint vao = 0, buffer = 0;
    int count = 0;
    Geometry(const Mesh& mesh) {
        count = int(mesh.size());
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glGenBuffers(1, &buffer);
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glBufferData(GL_ARRAY_BUFFER, sizeof(V) * mesh.size(), mesh.data(), GL_STATIC_DRAW);
        unsigned loc = 0;
        for (auto offset : {offsetof(V, position), offsetof(V, color), offsetof(V, joints), offsetof(V, weights)}) {
            glEnableVertexAttribArray(loc);
            glVertexAttribPointer(loc, loc < 2 ? 3 : 4, GL_FLOAT, GL_FALSE, sizeof(V),
                                  reinterpret_cast<void*>(offset));
            loc++;
        }
    }
    Geometry(const Geometry&) = delete;
    Geometry& operator=(const Geometry&) = delete;
    void draw() {
        glBindVertexArray(vao);
        glDrawArrays(GL_TRIANGLES, 0, count);
    }
    ~Geometry() {
        glDeleteBuffers(1, &buffer);
        glDeleteVertexArrays(1, &vao);
    }
};
Mesh room() {
    Mesh m;
    auto quad = [&](vec3 a, vec3 b, vec3 c, vec3 d, vec3 color) {
        for (auto v : {a, b, c, a, c, d}) m.push_back({v, color});
    };
    quad({-30, 0, -30}, {-30, 0, 30}, {30, 0, 30}, {30, 0, -30}, {.73f, .81f, .86f});
    quad({-20, 0, -4}, {20, 0, -4}, {20, 12, -4}, {-20, 12, -4}, {.66f, .74f, .79f});
    for (float x : {-3.f, -1.5f, 0.f, 1.5f, 3.f}) {
        const float k = .015f;
        quad({x - k, 0, -3.99f}, {x + k, 0, -3.99f}, {x + k, 5, -3.99f}, {x - k, 5, -3.99f}, {.53f, .62f, .69f});
    }
    quad({-10, 1.68f, -3.98f}, {10, 1.68f, -3.98f}, {10, 1.72f, -3.98f}, {-10, 1.72f, -3.98f}, {.46f, .58f, .66f});
    return m;
}

struct Screen {
    UI ui;
    GLuint program = viewer::createShaderProgram(std::filesystem::path(VIEWER_SHADER_DIR) / "player_locomotion.vert",
                                                 std::filesystem::path(VIEWER_SHADER_DIR) / "player_locomotion.frag");
    Geometry roomMesh{room()};
    float s = 1;
    int angle = 0;
    int x0 = 0, y0 = 0;
    ~Screen() { glDeleteProgram(program); }
    void viewport(int x, int y, int w, int h) {
        glViewport(x0 + int(x * s), y0 + int((720 - y - h) * s), int(w * s), int(h * s));
    }
    void scene(bool pov, Geometry& mesh, const PlayerPalette& skin, const PlayerLocomotionPose& pose) {
        if (pov)
            viewport(516, 80, 740, 416);
        else
            viewport(24, 80, 474, 580);
        glUseProgram(program);
        auto u = [&](const char* n) { return glGetUniformLocation(program, n); };
        const vec3 views[] = {vec3(1.98f, 1.41f, -2.16f), vec3(-2.32f, 1.32f, -1.78f), vec3(.67f, 1.38f, -3.04f)};
        auto eye = pov ? vec3(0, 1.702f, 0) : views[angle];
        auto target = pov ? eye + vec3(0, 0, -1) : vec3(0, .965f, -.175f);
        auto vp = glm::perspective(glm::radians(pov ? 60.f : 42.f), pov ? 740.f / 416 : 474.f / 580, .035f, 80.f) *
                  glm::lookAt(eye, target, vec3(0, 1, 0));
        glUniformMatrix4fv(u("viewProjection"), 1, GL_FALSE, glm::value_ptr(vp));
        glUniformMatrix4fv(u("joints"), skin.size(), GL_FALSE, glm::value_ptr(skin[0]));
        glUniform3fv(u("eye"), 1, glm::value_ptr(eye));
        glUniform3fv(u("feet[0]"), 1, glm::value_ptr(pose.legs[0].foot.sole));
        glUniform3fv(u("feet[1]"), 1, glm::value_ptr(pose.legs[1].foot.sole));
        glUniform1i(u("course"), 1);
        roomMesh.draw();
        glUniform1i(u("course"), 0);
        mesh.draw();
    }
    void draw(GLFWwindow* win, Geometry& full, Geometry& arms, const PlayerPalette& skin,
              const PlayerLocomotionPose& pose, const Trial& input, bool movie) {
        int w, h;
        glfwGetFramebufferSize(win, &w, &h);
        s = std::min(w / 1280.f, h / 720.f);
        x0 = int(.5f * (w - 1280 * s));
        y0 = int(.5f * (h - 720 * s));
        glClearColor(.042f, .083f, .137f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        angle = input.mode - 1;
        glEnable(GL_SCISSOR_TEST);
        glScissor(x0 + int(24 * s), y0 + int(60 * s), int(474 * s), int(580 * s));
        glClearColor(.83f, .88f, .92f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_DEPTH_TEST);
        scene(false, full, skin, pose);
        scene(true, arms, skin, pose);
        viewport(0, 0, 1280, 720);
        const auto bar = vec4(.085f, .145f, .20f, 1), grey = vec4(.65f, .73f, .81f, 1),
                   bright = vec4(.95f, .97f, .99f, 1);
        const auto mode = input.mode;
        const auto active = input.active;
        bool playing = input.age() < .5f;
        const auto color = playing ? tones[active] : grey;
        ui.label(24, 48, "Player rig    /    Punch study", bright, UI::heading);
        ui.rect(mode == 1 ? 511 : mode == 2 ? 703 : 892, 57, mode == 1 ? 124 : mode == 2 ? 117 : 127, 2, tones[0]);
        ui.label(516, 48, "01", mode == 1 ? tones[0] : grey, UI::mono);
        ui.label(544, 48, "Click + drag", mode == 1 ? bright : grey);
        ui.label(708, 48, "02", mode == 2 ? tones[0] : grey, UI::mono);
        ui.label(736, 48, "Tap or drag", mode == 2 ? bright : grey);
        ui.label(897, 48, "03", mode == 3 ? tones[0] : grey, UI::mono);
        ui.label(925, 48, "Choose hand", mode == 3 ? bright : grey);
        ui.rect(1132, 22, 124, 39, bar);
        ui.label(1146, 47, input.slow ? "0.5x  SLOW" : "1.0x  LIVE", tones[0], UI::mono);
        ui.rect(39, 96, 124, 29, vec4(.03f, .075f, .12f, .88f));
        ui.label(53, 115, "FULL BODY", bright, UI::mono);
        ui.rect(532, 96, 129, 29, vec4(.03f, .075f, .12f, .88f));
        ui.label(545, 115, "FIRST PERSON", bright, UI::mono);
        ui.ring({886, 288}, 6, vec4(.032f, .13f, .22f, .82f));
        ui.rect(884, 286, 4, 4, bright);
        ui.rect(516, 514, 740, 146, bar);
        ui.rect(516, 514, 4, 146, color);
        ui.label(543, 545, "INPUT", grey, UI::mono);
        ui.label(543, 578,
                 mode == 1   ? "Left click for straight"
                 : mode == 2 ? "Tap left for straight"
                             : "Left or right for hand",
                 bright, UI::heading);
        ui.label(543, 605,
                 mode == 1   ? "Right-drag sideways or up"
                 : mode == 2 ? "Left-drag sideways or up"
                             : "Tap or drag with that hand",
                 grey);
        if (playing) {
            std::string action = input.lastButton ? "RMB  " : "LMB  ";
            action += input.kind == Straight ? (mode == 1 ? "press" : "release")
                      : input.kind == Rising ? "drag up"
                      : input.trace.x > 0    ? "drag right"
                                             : "drag left";
            ui.label(543, 635, action, color, UI::mono);
        } else
            ui.label(543, 635, mode == 1 ? "Instant click" : "Straight on release", tones[0], UI::mono);
        ui.rect(846, 535, 1, 101, vec4(.2f, .31f, .40f, 1));
        const vec2 center(918, 585);
        ui.ring(center, 44, vec4(.21f, .31f, .39f, 1));
        ui.line(center - vec2(36, 0), center + vec2(36, 0), 1.5f, grey);
        ui.line(center - vec2(0, 36), center + vec2(0, 10), 1.5f, grey);
        ui.ring(center, 6, playing ? color : grey);
        if (playing) {
            if (input.kind == Straight)
                ui.ring(center, 14 + 9 * ease(input.age(), 0, .5f), color);
            else {
                auto delta = glm::normalize(input.trace) * vec2(36, -36);
                ui.line(center, center + delta, 5, color);
                ui.ring(center + delta, 6, color);
            }
        }
        ui.label(991, 545, "MOTION", grey, UI::mono);
        ui.label(991, 578, playing ? names[input.kind] : "Ready", bright, UI::heading);
        ui.label(991, 606, playing ? (active ? "Right hand" : "Left hand") : "Waiting for input", color);
        ui.rect(991, 630, 234, 4, vec4(.20f, .30f, .39f, 1));
        if (playing) ui.rect(991, 630, 234 * glm::clamp(input.age() * 2, 0.f, 1.f), 4, color);
        ui.label(24, 697, "LEFT", tones[0], UI::mono);
        ui.label(89, 697, "RIGHT", tones[1], UI::mono);
        ui.label(516, 697,
                 movie ? "Animation study    /    Scripted inputs    /    No hit detection"
                       : "1 - 3   Change input       Space   Slow motion       Esc   Close",
                 grey, UI::mono);
        ui.flush({1280, 720});
        GLenum err = glGetError();
        if (err) throw std::runtime_error(std::to_string(err));
    }
};

Trial& actor(GLFWwindow* win) {
    return *static_cast<Trial*>(glfwGetWindowUserPointer(win));
}
void assertInput(bool ok) {
    if (!ok) throw std::runtime_error("Gesture test failed");
}
void exercise() {
    Trial a;
    a.press(0);
    assertInput(a.age() == 0 && a.kind == Straight && a.active == 1);
    a.release(0);
    a.time = .1;
    a.press(1);
    a.move({13, 0});
    a.time = .8;
    a.move({24, 0});
    assertInput(a.start == 0);
    a.release(1);
    a.press(1);
    a.move({11, 0});
    assertInput(a.start == 0);
    a.move({2, 0});
    assertInput(a.kind == Arc && a.active == 0);
    a.time = 1.6;
    a.move({-26, 1});
    assertInput(a.active == 0);
    a.release(1);
    a.press(1);
    a.move({-24, 0});
    assertInput(a.kind == Arc && a.active == 1);
    a.release(1);
    a.time = 2.2;
    a.press(1);
    a.move({0, 27});
    assertInput(a.kind == Rising);
    a.cancel();
    a.mode = 2;
    a.time = 3;
    a.press(0);
    assertInput(a.ready());
    a.release(0);
    assertInput(a.kind == Straight && a.age() == 0);
    a.cancel();
    a.mode = 3;
    a.press(0);
    a.move({1, 26});
    assertInput(a.kind == Rising && a.active == 0);
    a.cancel();
    a.press(1);
    a.move({-14, 0});
    assertInput(a.active == 1 && a.kind == Arc);
    a.cancel();
    a.press(0);
    a.move({0, -27});
    a.release(0);
    assertInput(a.ready());
    a.mode = 2;
    a.press(1);
    a.move({-25, 0});
    a.release(1);
    assertInput(a.ready());
    a.press(0);
    a.cancel();
    a.release(0);
    assertInput(a.ready());
    std::cerr << "Gesture checks passed\n";
}
void run(GLFWwindow* win, bool movie, int frames) {
    const std::filesystem::path build(PLAYER_DEMO_BUILD_DIR);
    const auto modelFile = build / "multiplayer/assets/player/human.gdr";
    const auto keyFile = build / "private-player/human.key";
    const bool custom = std::filesystem::exists(modelFile) && std::filesystem::exists(keyFile);
    if (!custom) std::cerr << "Using built-in mannequin\n";
    const auto source = custom ? mannequin(modelFile, keyFile) : mannequin({}, {});
    const playerRig::Side left(0), right(1);
    // Keep triangles whole. Dominant hand weights mark the rigid hands
    // replaced by the two gloves, and arm weights select the first-person mesh.
    Mesh full, arms;
    for (std::size_t k = 0; k < source.size(); k += 3) {
        float hands = 0, limbs = 0;
        for (int i = 0; i < 3; i++) {
            const auto v = source[k + i];
            hands += sumWeights(v, {left.hand, right.hand});
            limbs += sumWeights(v, {left.arm, left.forearm, right.arm, right.forearm, left.hand, right.hand});
        }
        if (hands > 1.55f) continue;
        for (int i = 0; i < 3; i++) {
            auto v = source[k + i];
            if (limbs > 1.5f) arms.push_back(v);
            full.push_back(v);
        }
    }
    for (int i : {0, 1}) {
        mitt(full, i);
        mitt(arms, i);
    }
    Geometry fullBody(full), firstPerson(arms);
    Screen display;
    Model model;
    model.primitives.resize(1);
    model.draws.push_back({0, mat4(1), "terrain"});
    for (auto p : {vec3(-12, 0, -12), vec3(-12, 0, 12), vec3(12, 0, 12), vec3(12, 0, -12)})
        model.primitives.front().vertices.push_back({p, vec3(0, 1, 0), {}, vec4(1)});
    model.primitives.front().indices = {0, 1, 2, 0, 2, 3};
    CollisionWorld world(model);
    FPSState movement;
    movement.feet = {0, .002f, 0};
    movement.grounded = true;
    PlayerGaits gaits(VIEWER_PLAYER_GAITS);
    PlayerLocomotion motion(gaits);
    motion.reset(movement, world);
    Trial trial;
    trial.slow = movie;
    glfwSetWindowUserPointer(win, &trial);
    glfwSetKeyCallback(win, [](GLFWwindow* w, int key, int, int action, int) {
        if (action != GLFW_PRESS) return;
        if (key == GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(w, 1);
        if (key == GLFW_KEY_SPACE) actor(w).slow = !actor(w).slow;
        if (key >= GLFW_KEY_1 && key <= GLFW_KEY_3) {
            actor(w).cancel();
            actor(w).mode = key - GLFW_KEY_0;
        }
    });
    glfwSetWindowFocusCallback(win, [](GLFWwindow* w, int focus) {
        if (!focus) actor(w).cancel();
    });
    glfwSetMouseButtonCallback(win, [](GLFWwindow* w, int button, int action, int) {
        if (button != 0 && button != 1) return;
        auto& control = actor(w);

        if (action == GLFW_PRESS) {
            glfwGetCursorPos(w, &control.mouseX, &control.mouseY);
            control.press(button);
        } else
            control.release(button);
    });
    glfwSetCursorPosCallback(win, [](GLFWwindow* w, double x, double y) {
        auto& t = actor(w);
        t.move({float(x - t.mouseX), float(t.mouseY - y)});
        t.mouseX = x;
        t.mouseY = y;
    });
    double last = glfwGetTime(), accumulated = 0;
    int wi, he;
    glfwGetFramebufferSize(win, &wi, &he);
    if (movie && (wi != 1280 || he != 720)) throw std::runtime_error("framebuffer size");
    std::vector<char> image(movie ? wi * he * 3 : 0);
    for (int frame = 0; !glfwWindowShouldClose(win) && (!movie || frame < frames); frame++) {
        auto now = glfwGetTime();
        auto dt = movie ? 1. / 60 : std::min(.06, now - last);
        last = now;
        if (trial.slow) dt *= .5;
        trial.time += dt;
        if (!movie) {
            glfwPollEvents();
        } else
            trial.demo(frame);
        accumulated += dt;
        while (accumulated >= 1. / 120) {
            motion.update(1.f / 120, movement, world);
            accumulated -= 1. / 120;
        }
        auto pose = motion.pose();
        auto skin = poseFor(pose, trial);
        for (auto& m : skin)
            for (int c = 0; c < 4; c++)
                for (int r = 0; r < 4; r++)
                    if (!std::isfinite(m[c][r])) throw std::runtime_error("Invalid joint");
        display.draw(win, fullBody, firstPerson, skin, pose, trial, movie);
        if (movie) {
            glReadPixels(0, 0, wi, he, GL_RGB, GL_UNSIGNED_BYTE, image.data());
            if (glGetError()) throw std::runtime_error("Readback error");
            std::cout << "P6\n1280 720\n255\n";
            for (int y = he - 1; y >= 0; y--) std::cout.write(image.data() + y * wi * 3, wi * 3);
        }
        if (movie && !std::cout) throw std::runtime_error("Could not write frame");
        glfwSwapBuffers(win);
    }
}
} // namespace

int main(int argc, char** argv) try {
    exercise();
    if (argc == 2 && std::string(argv[1]) == "--check") return 0;
    const bool movie = argc == 3 && std::string(argv[1]) == "--record";
    const int frames = movie ? std::stoi(argv[2]) : 0;
    if (argc != 1 && (!movie || frames < 1 || frames > 1080))
        throw std::invalid_argument("Usage: player_punch_demo [--check | --record FRAMES (1-1080)]");
    if (!glfwInit()) throw std::runtime_error("GLFW unavailable");
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 4);
    auto* w = viewer::createApplicationWindow({1280, 720}, "Punch study", viewer::WindowMode::Windowed, movie);
    if (!w) throw std::runtime_error("window creation");
    glfwMakeContextCurrent(w);
    viewer::initializeOpenGL();
    glfwSwapInterval(movie ? 0 : 1);
    std::cerr << glGetString(GL_RENDERER) << "\n";
    run(w, movie, frames);
    glfwDestroyWindow(w);
    glfwTerminate();
} catch (const std::exception& e) {
    glfwTerminate();
    std::cerr << e.what() << "\n";
    return 1;
}
