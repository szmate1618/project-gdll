#include "renderer.hpp"
#include "file_fingerprint.hpp"
#include "streetlight_layer.hpp"

#include <GLFW/glfw3.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
constexpr int width = 640, height = 360;
using Image = std::vector<unsigned char>;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Frame {
    GLuint count;
    Image image;
};

void check(const std::filesystem::path& directory, viewer::SceneDepthMode mode) {
    std::filesystem::create_directories(directory);
    const auto poles = directory / "poles.instances.json";
    const auto lights = directory / "streetlights.instances.json";
    std::ofstream(poles) << "fixture";
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR);
    renderer.setSceneDepthMode(mode);
    renderer.resize(width, height);
    renderer.setShadows(false);
    renderer.setFlashlight(false);
    viewer::Camera camera;
    camera.setPosition({0, 2, 0});
    camera.setOrientation(-90, 0);
    GLuint query;
    glGenQueries(1, &query);
    const auto frame = [&](double hour, double time) {
        renderer.setDayNightLighting(viewer::dayNightLighting(hour));
        Frame result{0, Image(width * height * 3)};
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        renderer.render(camera, time);
        glEndQuery(GL_PRIMITIVES_GENERATED);
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &result.count);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, result.image.data());
        return result;
    };
    const auto dark = frame(0, 1);
    const auto day = frame(12, 1);
    require(dark.count == 0, "Streetlights must default off");
    renderer.setStreetlights(poles);
    const auto enabledDay = frame(12, 1);
    require(enabledDay.count == 0 && enabledDay.image == day.image && frame(17.9, 1).count == 0,
            "No streetlight work should be submitted with the sun above the horizon");

    // The file only becomes available at sunset. This also catches eager
    // loading or an attempted initialization on a daylight frame.
    std::ofstream(lights) << R"({"schema":"godollo.streetlights","version":1,"poles_sha256":")"
        << viewer::fileSha256(poles) << R"(","pool_radius":4,"lamps":[
        {"id":"a","bulb":[-4,5,-12],"center":[-4,-12],"phase":0,"flicker":true,
         "pool":[[-8,0,-8],[0,0,-8],[0,0,-16],[-8,0,-8],[0,0,-16],[-8,0,-16]]},
        {"id":"b","bulb":[4,5,-12],"center":[4,-12],"phase":0,"flicker":false,
         "pool":[[0,0,-8],[8,0,-8],[8,0,-16],[0,0,-8],[8,0,-16],[0,0,-16]]}]})";
    const auto on = frame(0, 1);
    require(on.count > 0, "Night must draw the working lamps");
    require(frame(0, 1).image == on.image, "Frozen lamp time must be repeatable");
    const auto energy = [&](const Frame& shot, int side, int upper) {
        int red = 0;
        for (int y = upper * height/2; y < (upper+1) * height/2; ++y)
            for (int x = side * width/2; x < (side+1) * width/2; ++x) {
                const auto offset = (y * width + x) * 3;
                red += int(shot.image[offset]) - dark.image[offset];
            }
        return red;
    };
    bool dipped = false;
    for (int part : {0, 1}) {
        require(energy(on, 0, part) > 1000 && energy(on, 1, part) > 1000,
                "Both bulbs and ground pools must brighten");
    }
    for (int i = 0; i < 80 && !dipped; ++i) {
        const auto shot = frame(0, i / 16.);
        for (int part : {0, 1})
            require(energy(shot, 1, part) == energy(on, 1, part), "Steady lamp changed during a dropout");
        dipped = energy(shot, 0, 0) < energy(on, 0, 0) / 2 && energy(shot, 0, 1) < energy(on, 0, 1) / 2;
    }
    require(dipped, "Flickering bulb and pool must dim together");
    camera.setOrientation(90, 0);
    require(frame(0, 1).count == 0, "Lamps behind the camera must be culled");
    camera.setOrientation(-90, 0);
    camera.setPosition({0, 2, 200});
    require(frame(0, 1).count == 0, "Distant lamps must be culled");
    camera.setPosition({0, 2, 0});
    const auto morning = frame(12, 1);
    require(morning.count == 0 && morning.image == day.image, "Dawn must retire the entire lamp pass");
    renderer.setStreetlights({});
    require(frame(0, 1).image == dark.image, "Disabling must restore the original night");
    glDeleteQueries(1, &query);
    viewer::Renderer::checkErrors("streetlight rendering");

    std::ofstream(poles) << "changed";
    bool rejected = false;
    try { (void)viewer::loadStreetlights(poles); }
    catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "Stale pole placements must invalidate streetlights");
}
} // namespace

int main() {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width, height, "Streetlight regression", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    const auto root = std::filesystem::current_path() /
        ("streetlight-fixture-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    int result = 0;
    try {
        viewer::initializeOpenGL();
        check(root / "conventional", viewer::SceneDepthMode::Conventional24);
        if (viewer::sceneClipControl()) check(root / "reversed", viewer::SceneDepthMode::Reversed32);
        std::cout << "Streetlight rendering passed (" << glGetString(GL_RENDERER) << ")\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    std::filesystem::remove_all(root);
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
