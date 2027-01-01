#include "renderer.hpp"
#include "file_fingerprint.hpp"
#include "streetlight_layer.hpp"
#include "streetlight_fixture.hpp"
#include "player_body_renderer.hpp"
#include "vehicle_layer.hpp"
#include "physics_world.hpp"
#include <glm/gtc/matrix_transform.hpp>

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

viewer::AnimatedModel marker() {
    viewer::AnimatedModel asset;
    asset.frameCount = 2;
    asset.duration = 1;
    asset.model.materials.emplace_back();
    auto& mesh = asset.model.primitives.emplace_back();
    mesh.material = 0;
    for (glm::vec3 p : {glm::vec3(-.4f, .3f, 0), {.4f, .3f, 0}, {.4f, 1.3f, 0}, {-.4f, 1.3f, 0}}) {
        auto& vertex = mesh.vertices.emplace_back();
        vertex.position = p;
        vertex.normal = {0, 0, 1};
    }
    mesh.indices = {0, 1, 2, 0, 2, 3};
    auto& animation = asset.animation.emplace_back();
    for (int frame = 0; frame < 2; ++frame)
        for (const auto& vertex : mesh.vertices)
            animation.frames.push_back({glm::vec4(vertex.position, 1), glm::vec4(vertex.normal, 0)});
    return asset;
}

void checkReceivers() {
    streetlight_fixture::Lamp lamp;
    viewer::ZombieLayer zombies;
    zombies.assets.push_back(marker());
    for (float x : {-2.6f, 3.8f}) {
        auto& npc = zombies.instances.emplace_back();
        npc.transform = npc.restTransform = npc.restRoot = glm::translate(glm::mat4(1), {x, 0, 0});
    }
    zombies.rebuildSpatialIndex();
    viewer::DogLayer dogs;
    dogs.assets.push_back(marker());
    dogs.assetBounds.push_back({{-.4f, .3f, 0}, {.4f, 1.3f, 0}});
    dogs.lodAssets.resize(1);
    auto& dog = dogs.instances.emplace_back();
    dog.transform = dog.root = glm::translate(glm::mat4(1), {-1.4f, 0, 0});
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics);
    cars.add({.35f, .8f, 0});
    viewer::PlayerBodyRenderer local(VIEWER_SHADER_DIR);
    viewer::PlayerBodyPose pose;
    pose.enabled = true;
    pose.parts.fill(glm::translate(glm::mat4(1), {2.15f, .8f, 0}));
    viewer::Camera camera;
    camera.setOrientation(-90, 0);
    viewer::Renderer renderer({}, VIEWER_SHADER_DIR, nullptr, &zombies, nullptr, &dogs);
    renderer.resize(width, height);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setFlashlight(false);
    renderer.setNight(true);
    renderer.setZombieDistanceDetail(false);
    renderer.updateVehicles(cars);
    const auto sample = [&](float distance, float time) {
        camera.setPosition({0, .8f, distance});
        const auto vp = camera.projection(float(width) / height) * camera.view();
        renderer.render(camera, time, [&] {
            local.drawPose(pose, vp, width, height, 0, renderer.streetlightFrame());
        });
        std::array<int, 5> values{};
        int i = 0;
        for (const float x : {-2.6f, -1.4f, .35f, 2.15f, 3.8f}) {
            const auto clip = vp * glm::vec4(x, .8f, 0, 1);
            std::array<unsigned char, 3> rgb{};
            glReadPixels(int((clip.x / clip.w + 1) * width / 2), height/2, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
            values[i++] = rgb[0];
        }
        viewer::Renderer::checkErrors("streetlight receivers");
        return values;
    };
    renderer.setNight(false);
    const auto day = sample(10, 1);
    renderer.setNight(true);
    const auto off = sample(10, 1);
    const auto carDraws = renderer.vehicleStats().drawCalls;
    const auto npcDraws = renderer.zombieDrawCalls();
    renderer.setNight(false);
    renderer.setStreetlights(lamp.poles);
    auto spawn = camera;
    spawn.setPosition({500, 2, 500});
    viewer::GraphicsSettings settings;
    settings.shadowCasters = viewer::ShadowCasters::None;
    settings.cosmeticDetail = viewer::CosmeticDetail::Full;
    settings.distantScenery = viewer::distantSceneryDisabledIndex;
    const auto* prepared = viewer::initializeRendererSettings(renderer, {}, settings, spawn, cars);
    require(prepared && !renderer.streetlightFrame(), "A distant spawn must prepare lamps without leaving them bound");
    local.prepareStreetlights(*prepared);
    // A second load at sunset would reject this manifest and lose the lamp.
    std::ofstream(lamp.poles) << "changed after loading";
    renderer.resize(width, height);
    require(sample(10, 1) == day, "Hidden night draws changed the starting daylight");
    renderer.setNight(true);
    const auto on = sample(10, 1);
    require(renderer.vehicleStats().drawCalls == carDraws && renderer.zombieDrawCalls() == npcDraws,
            "Street lighting split instanced draws");
    const auto dim = sample(10, 0);
    for (int i = 0; i < 4; ++i) {
        require(on[i] > off[i] + 8, "Missing street lighting on a zombie, dog, car or local body");
        require(on[i] > dim[i] + 8, "A lit surface did not flicker with the lamp");
    }
    require(on[4] == off[4], "Lamp leaked beyond the clipped pavement");
    const auto fading = sample(45, 1);
    require(fading[0] < on[0] && fading[0] > off[0], "Missing 40-50 m light fade");
    require(sample(54, 1)[0] == off[0], "Actor received street lighting beyond 50 m");
    require(sample(10, 1) == on, "Returning to the same grid cell changed street lighting");
    renderer.setCosmeticDetail(viewer::CosmeticDetail::Off, {});
    require(sample(10, 1)[2] > off[2] + 8, "Off lost the streetlight on the car");
    renderer.setCosmeticDetail(viewer::CosmeticDetail::Full, {});
    require(sample(10, 1) == on, "Restoring vehicle finishes changed street lighting");
    renderer.setNight(false);
    require(sample(10, 1) == day, "A lit object retained a streetlight after sunrise");
    renderer.setNight(true);
    renderer.setVehicleInstancing(false);
    require(sample(10, 1)[2] == on[2], "Single-car lighting disagrees with instanced lighting");
    renderer.setPlayerAttributes(viewer::PlayerAttributes{});
    const auto eyesight = sample(10, 1);
    renderer.warmMaterials(spawn, {}, nullptr, viewer::CosmeticDetail::Full);
    require(!renderer.streetlightFrame() && sample(10, 1) == eyesight,
            "Streetlight startup changed the first live player view");
    renderer.setStreetlights({});
    const auto noLights = sample(10, 1);
    require(eyesight[0] > noLights[0] + 8 && eyesight[1] > noLights[1] + 8,
            "Player eyesight lost street lighting on actors");
}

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
    require(dark.count == 0, "A scene without a pole manifest must skip the lamp pass");
    renderer.setStreetlights(poles);
    const auto enabledDay = frame(12, 1);
    require(enabledDay.count == 0 && enabledDay.image == day.image && frame(17.9, 1).count == 0,
            "No streetlight work should be submitted with the sun above the horizon");

    // Direct renderer users can still defer loading by skipping scene warm-up.
    // The file only becomes available at sunset.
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
        checkReceivers();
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
