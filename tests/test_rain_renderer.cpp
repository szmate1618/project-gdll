#include "renderer.hpp"
#include "rain_renderer.hpp"
#include "physics_world.hpp"
#include "vehicle_layer.hpp"

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
constexpr int width = 640, height = 480;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

viewer::Camera camera() {
    viewer::Camera view;
    view.setPosition({0, 1.7f, 0});
    view.look(0, 200);
    return view;
}

std::vector<unsigned char> pixels() {
    std::vector<unsigned char> image(width * height * 3);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, image.data());
    return image;
}

std::size_t changed(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b) {
    std::size_t result = 0;
    for (std::size_t i = 0; i < a.size(); i += 3)
        if (a[i] != b[i] || a[i + 1] != b[i + 1] || a[i + 2] != b[i + 2]) ++result;
    return result;
}

double addedBrightness(const std::vector<unsigned char>& rain, const std::vector<unsigned char>& sky,
                       int x0, int x1, int y0, int y1) {
    double result = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const auto i = static_cast<std::size_t>((y * width + x) * 3);
            for (int c = 0; c < 3; ++c) result += static_cast<int>(rain[i + c]) - sky[i + c];
        }
    return result / ((x1 - x0) * (y1 - y0) * 3);
}

void checkRain() {
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR);
    renderer.setShadows(false);
    renderer.resize(width, height);
    const auto view = camera();
    renderer.render(view);
    const auto dry = pixels();
    renderer.setRain(true);
    renderer.render(view, 0);
    const auto first = pixels();
    require(changed(first, dry) > 300, "Enabled rain must draw visible streaks");
    renderer.render(view, 0.25);
    require(changed(pixels(), first) > 300, "Rain must move as animation time advances");
    renderer.render(view, 0);
    require(pixels() == first, "Frozen animation time must produce repeatable rain");
    renderer.setRain(false);
    renderer.render(view);
    require(pixels() == dry, "Disabling rain must restore the dry scene");

    renderer.setNight(true);
    renderer.render(view);
    const auto nightSky = pixels();
    renderer.setRain(true);
    renderer.render(view);
    const auto nightRain = pixels();
    const auto core = addedBrightness(nightRain, nightSky, 260, 380, 180, 300);
    const auto outside = addedBrightness(nightRain, nightSky, 0, 100, 0, height);
    require(core > outside * 1.5 && core > 0.2,
            "Night rain must brighten inside the camera flashlight cone");
    renderer.setFlashlight(false);
    renderer.render(view);
    const auto unlitRain = pixels();
    const auto unlitCore = addedBrightness(unlitRain, nightSky, 260, 380, 180, 300);
    require(unlitCore < core * .5 && changed(unlitRain, nightSky) > 300,
            "Flashlight off must remove beam illumination while keeping night rain visible");
    renderer.setFlashlight(true);
    renderer.render(view);
    require(pixels() == nightRain, "Re-enabling the flashlight must restore its rain illumination");
    renderer.setDayNightLighting(viewer::dayNightLighting(17.7));
    renderer.render(view, 0.25);
    const auto dusk = pixels();
    renderer.setDayNightLighting(viewer::dayNightLighting(17.7001));
    renderer.render(view, 0.25);
    const auto nextDusk = pixels();
    for (std::size_t i = 0; i < dusk.size(); ++i)
        require(std::abs(static_cast<int>(dusk[i]) - nextDusk[i]) <= 2,
                "Rain and its flashlight response must fade continuously through twilight");
    viewer::Renderer::checkErrors("rain visibility, animation, and cycle lighting");
}

void checkRainBeams() {
    // All cars stay behind the camera. Only rain can change in this empty view.
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics);
    cars.add({80, .8f, 4});
    cars.add({0, .8f, 8});
    cars.add({0, .8f, 36});
    cars.add({-1.6f, .8f, 3}, glm::radians(180.f));
    cars.add({1.6f, .8f, 3}, glm::radians(180.f));
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setShadows(false);
    renderer.setFlashlight(false);
    renderer.setRain(true);
    auto view = camera();
    view.setOrientation(-90, 0);
    const auto frame = [&] {
        renderer.render(view, .5);
        return pixels();
    };
    renderer.updateVehicles(cars);
    const auto daylight = frame();
    renderer.setNight(true);
    const auto dark = frame();
    renderer.updateVehicles(cars, {}, {1});
    const auto remote = frame();
    renderer.setRemoteHeadlightRange(2);
    require(frame() == dark, "A 2 m beam behind the camera must not reach the rain");
    renderer.setRemoteHeadlightRange(0);
    require(frame() == dark, "Turning off other headlights must also remove them from rain");
    renderer.updateVehicles(cars, 1);
    const auto lit = frame();
    require(remote == lit, "A nearby driver's headlights must illuminate rain like the local driver's");
    renderer.setRemoteHeadlightRange(60);
    require(changed(lit, dark) > 300 && addedBrightness(lit, dark, 240, 400, 150, 300) > .2,
            "The occupied car must illuminate rain beyond two metres");
    auto car = cars.pose(1);
    car.damage.bits = 3u << (2 * viewer::VehicleDamage::FrontLeft);
    cars.setPose(1, car, {});
    const auto single = frame();
    require(addedBrightness(lit, single, 0, width, 0, height) > 0 &&
            addedBrightness(single, dark, 0, width, 0, height) > 0,
            "Losing one headlight must dim the rain while leaving the surviving lamp active");
    car.damage.bits |= 3u << (2 * viewer::VehicleDamage::FrontRight);
    cars.setPose(1, car, {});
    require(frame() == dark, "Broken headlights must leave rain dark");
    car.damage.bits = 0;
    cars.setPose(1, car, {});
    renderer.setVehicleLighting(false);
    require(frame() == dark, "Disabling vehicle lighting must also remove headlight illumination from rain");
    renderer.setVehicleLighting(true);
    // Two closer cars facing away must leave the driver's beam active.
    renderer.updateVehicles(cars, 1, {1, 3, 4});
    renderer.setFlashlight(true);
    require(frame() == lit, "Drivers must see the same beam without a duplicate or a held flashlight");
    renderer.setNight(false);
    const auto litDay = frame();
    require(changed(litDay, daylight) > 30 && addedBrightness(litDay, daylight, 240, 400, 150, 300) > 0,
            "Headlights must still brighten rain in daylight");
    renderer.setNight(true);
    renderer.setFlashlight(false);
    renderer.updateVehicles(cars, {}, {2});
    require(frame() == dark, "Distant headlights must leave the rain unlit");
    auto pose = cars.pose(1);
    pose.chassis.rotation = glm::angleAxis(glm::radians(180.f), glm::vec3(0, 1, 0));
    cars.setPose(1, pose, {});
    renderer.updateVehicles(cars, 1);
    require(frame() == dark, "Rain lighting must turn with the car");

    viewer::FlashlightView light;
    light.position = view.position();
    light.direction = glm::normalize(glm::vec3(.45f, 0, -1));
    renderer.setRemoteFlashlights({light});
    const auto right = frame();
    require(addedBrightness(right, dark, width/2, width, 0, height) > .1 &&
            addedBrightness(right, dark, 0, width/2, 0, height) == 0,
            "A remote flashlight must brighten rain only in its own beam");
    renderer.setVehicleLighting(false);
    renderer.updateVehicles(cars, 2);
    require(frame() == right, "Disabling vehicle lighting must preserve flashlight illumination of rain");
    renderer.setVehicleLighting(true);
    renderer.updateVehicles(cars);
    auto away = light;
    away.direction = {0, 0, 1};
    away.position.z = 2;
    light.position.z = 5;
    renderer.setRemoteFlashlights({light, away, away});
    require(frame() == dark, "Only the closest two remote flashlights may affect rain");
    light.position = view.position();
    renderer.setRemoteFlashlights({away, away, light});
    require(frame() == right, "A nearby flashlight must displace a farther one regardless of player order");
    light.position.z = 31;
    light.direction = {0, 0, -1};
    renderer.setRemoteFlashlights({light});
    require(frame() == dark, "Remote flashlights beyond the rain cutoff must be skipped");
    renderer.setRemoteFlashlights({});
    require(frame() == dark, "Removing lights must clear previous rain illumination");
    viewer::Renderer::checkErrors("rain headlights and remote flashlights");
}

void checkOcclusion() {
    viewer::Model model;
    viewer::Material material;
    material.unlit = true;
    model.materials.push_back(material);
    viewer::Primitive wall;
    wall.material = 0;
    for (const auto xy : {glm::vec2(-10, -10), glm::vec2(10, -10), glm::vec2(10, 10), glm::vec2(-10, 10)}) {
        viewer::Vertex vertex;
        vertex.position = {xy.x, xy.y + 1.7f, -0.15f};
        vertex.normal = {0, 0, 1};
        vertex.color = {0.1f, 0.1f, 0.1f, 1};
        wall.vertices.push_back(vertex);
    }
    wall.indices = {0, 1, 2, 0, 2, 3};
    model.primitives.push_back(wall);
    model.draws.push_back({0, glm::mat4(1), "rain-occluding-wall"});
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    renderer.render(camera());
    const auto dry = pixels();
    renderer.setRain(true);
    renderer.render(camera(), 0.25);
    require(pixels() == dry, "Opaque scene depth must block rain behind it");
    auto flash = viewer::dayNightLighting(0);
    viewer::applyRainLightning(flash, 8);
    renderer.setDayNightLighting(flash);
    renderer.render(camera(), 8);
    const auto litWall = pixels();
    flash.lightning = {};
    renderer.setDayNightLighting(flash);
    renderer.render(camera(), 8);
    require(pixels() == litWall, "The bolt must stay behind opaque walls during a flash");
    renderer.setNight(false);
    renderer.setRain(false);
    renderer.render(camera());
    require(pixels() == dry, "Rain must leave scene depth and subsequent draws intact");
}

void checkShelter() {
    // Both roof instances are outside the horizontal camera's rain volume.
    // The upper one must shelter the room even if the lower one is drawn last.
    viewer::Model model;
    viewer::Primitive roof;
    for (const auto xz : {glm::vec2(-25, -25), glm::vec2(25, -25), glm::vec2(25, 25), glm::vec2(-25, 25)}) {
        viewer::Vertex vertex;
        vertex.position = {xz.x, 0, xz.y};
        vertex.normal = {0, 1, 0};
        roof.vertices.push_back(vertex);
    }
    roof.indices = {0, 2, 1, 0, 3, 2};
    // Put an unrelated triangle first in the same page. The shelter pass
    // must use both the roof's base vertex and its nonzero index offset.
    auto other = roof;
    other.indices.resize(3);
    for (auto& vertex : other.vertices) vertex.position.z += 500;
    model.primitives.push_back(other);
    model.draws.push_back({0, glm::mat4(1), "building_other_roof"});
    model.primitives.push_back(roof);
    const glm::vec3 inside(-86, 2, 113);
    const auto at = [&](float y) { return glm::translate(glm::mat4(1), glm::vec3(inside.x, y, inside.z)); };
    model.draws.push_back({1, at(68), "building_high_roof"});
    model.draws.push_back({1, at(-16), "building_low_roof"});
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setShadows(false);
    renderer.setRoofBatching(false);
    renderer.resize(width, height);
    auto view = camera();
    view.setOrientation(-90, 0);
    const auto frame = [&](glm::vec3 position) {
        view.setPosition(position);
        renderer.render(view, 0.25);
        return pixels();
    };
    const auto edge = inside + glm::vec3(25, 0, 0);
    const auto outside = inside + glm::vec3(60, 0, 0);
    const auto above = inside + glm::vec3(0, 68, 0);
    // Both roofs are out of frame. An unnecessary shelter pass would still
    // submit triangles, even though the dry image would look identical.
    const auto checkDry = [&] {
        GLuint query, primitives;
        glGenQueries(1, &query);
        view.setPosition(inside);
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        renderer.render(view, 0.25);
        glEndQuery(GL_PRIMITIVES_GENERATED);
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &primitives);
        glDeleteQueries(1, &query);
        require(primitives == 0, "Dry frames must submit neither shelter nor rain geometry");
    };
    auto flash = viewer::dayNightLighting(0);
    viewer::applyRainLightning(flash, 8);
    renderer.setDayNightLighting(flash);
    checkDry();
    renderer.setNight(false);
    checkDry();
    const auto dry = pixels();
    const auto dryEdge = frame(edge), dryOutside = frame(outside), dryAbove = frame(above);
    renderer.setRain(true);
    renderer.setWeather({});
    checkDry();
    viewer::WeatherState shower;
    shower.rain = .25f;
    renderer.setWeather(shower);
    const auto drizzle = changed(frame(outside), dryOutside);
    shower.rain = 1.f;
    renderer.setWeather(shower);
    require(drizzle > 0 && changed(frame(outside), dryOutside) > drizzle * 2,
            "Showers must draw fewer drops than a storm");
    require(frame(inside) == dry, "An offscreen roof must shelter every streak underneath it");
    const auto wetEdge = frame(edge);
    require(addedBrightness(wetEdge, dryEdge, 0, width / 2 - 20, 0, height) == 0 &&
            addedBrightness(wetEdge, dryEdge, width / 2 + 20, width, 0, height) > 0,
            "Looking along a roof edge must preserve rain only on the open side");
    require(changed(frame(outside), dryOutside) > 300, "Leaving the building must clear stale shelter");
    require(changed(frame(above), dryAbove) > 300, "Rain must remain visible above the roof");
    require(frame(inside) == dry, "Descending under a roof must restore shelter");
    renderer.setSceneDepthMode(viewer::SceneDepthMode::Conventional24);
    frame(outside);
    require(frame(inside) == dry, "Shelter must work with conventional depth and no shadow maps");
    frame(outside);
    renderer.setRain(false);
    checkDry();
    viewer::Renderer::checkErrors("rain shelter");
}

void addSurface(viewer::Model& model, const char* name, float x, float y, float halfWidth = 30.f) {
    viewer::Material material;
    material.baseColor = {.075f, .075f, .075f, 1};
    material.doubleSided = material.unlit = true;
    viewer::Primitive mesh;
    mesh.material = static_cast<int>(model.materials.size());
    for (const auto offset : {glm::vec2(-1,-1), glm::vec2(1,-1), glm::vec2(1,1), glm::vec2(-1,1)}) {
        viewer::Vertex vertex;
        vertex.position = {halfWidth * offset.x, 0, 30 * offset.y};
        vertex.normal = {0, 1, 0};
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = {0,2,1,0,3,2};
    model.draws.push_back({model.primitives.size(), glm::translate(glm::mat4(1), glm::vec3(x,y,0)), name});
    model.primitives.push_back(mesh);
    model.materials.push_back(material);
}

void checkWetAsphalt() {
    viewer::Model model;
    addSurface(model, "roads_asphalt", -15, 0, 15);
    addSurface(model, "roads_gravel", 15, 0, 15);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    auto view = camera();
    view.setOrientation(-90, -25);
    renderer.render(view);
    const auto dry = pixels();
    renderer.setRain(true, {false, false});
    renderer.render(view, .5);
    const auto plain = pixels();
    renderer.setRain(true, {true, false, false});
    renderer.render(view, .5);
    const auto wet = pixels();
    require(addedBrightness(wet, plain, 80, 260, 20, 90) < -10,
            "Near wet asphalt must darken");
    require(addedBrightness(wet, plain, 80, 260, 365, 395) > 10,
            "Wet asphalt viewed at a grazing angle must pick up the sky");
    renderer.setTerrainGrass(false);
    renderer.render(view, .5);
    const auto wetWithoutGrain = pixels();
    renderer.setTerrainGrass(true);
    renderer.setCosmeticDetail(viewer::CosmeticDetail::Off, model);
    renderer.render(view, .5);
    require(pixels() == wetWithoutGrain, "Off must keep wet asphalt without the cosmetic road texture");
    renderer.setCosmeticDetail(viewer::CosmeticDetail::Full, model);
    renderer.render(view, .5);
    require(pixels() == wet, "Restoring road detail changed the wet asphalt");
    for (int y = 0; y < height; ++y) {
        const auto first = (y * width + width/2) * 3;
        require(std::equal(plain.begin()+first, plain.begin()+first+width*3/2, wet.begin()+first),
                "A following gravel draw must stay dry");
    }
    renderer.setDistantSceneDistance(1.f);
    renderer.setDistantSceneCache(true);
    renderer.render(view, .5, {}, 0.0);
    require(renderer.distantCacheStats().refreshed &&
            addedBrightness(pixels(), plain, 80, 260, 20, 90) < -10,
            "The far capture must shade asphalt with the same wet material");
    renderer.setWeather({});
    renderer.render(view, .5, {}, .0002);
    require(renderer.distantCacheStats().refreshed && pixels() == dry,
            "Clearing weather must restore dry asphalt while rain resources stay loaded");
    viewer::WeatherState storm;
    storm.rain = 1;
    renderer.setWeather(storm);
    renderer.render(view, .5, {}, .0005);
    require(renderer.distantCacheStats().refreshed && addedBrightness(pixels(), plain, 80, 260, 20, 90) < -10,
            "Another storm must restore wet roads");
    renderer.setRain(true, {false, false});
    renderer.render(view, .5, {}, .001);
    require(renderer.distantCacheStats().refreshed &&
            std::abs(addedBrightness(pixels(), plain, 80, 260, 20, 90)) < 1,
            "Toggling wet roads must discard cached asphalt immediately");
    renderer.setDistantSceneCache(false);
    renderer.setRain(false);
    renderer.render(view, .5);
    require(dry == pixels(), "Turning rain off must restore the dry asphalt shader");

    // Put both surfaces wholly in front of the camera so the atlas can
    // capture the complete bounds. Isolate wet shading from falling drops.
    view.setPosition({0, 1.7f, 40});
    view.setOrientation(-90, -5);
    renderer.setSceneryAtlas(true);
    renderer.setDistantSceneCache(true);
    renderer.setRain(true, {true, false, false});
    renderer.setWeather({});
    renderer.render(view, .5);
    const auto dryTiles = pixels();
    viewer::WeatherState drying;
    drying.roadWetness = 1;
    renderer.setWeather(drying);
    renderer.render(view, .5);
    require(renderer.distantCacheStats().atlasUpdates == 2 && pixels() != dryTiles,
            "The atlas must refresh the asphalt shader after rain");
    renderer.setWeather({});
    renderer.render(view, .5);
    require(renderer.distantCacheStats().refreshed && pixels() == dryTiles,
            "Drying must replace the wet asphalt tile");
}

void checkPuddles() {
    viewer::Model model;
    addSurface(model, "roads_procedural_asphalt", 0, 0);
    addSurface(model, "building_test_roof", -15, 8, 15);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    auto view = camera();
    view.setOrientation(-90, -32);
    const auto frame = [&](bool puddles, double time) {
        renderer.setRain(true, {true, false, puddles, false});
        renderer.render(view, time);
        return pixels();
    };
    const auto wet = frame(false, .7);
    const auto first = frame(true, .7);
    require(changed(wet, first) > 2000, "Exposed asphalt must have distinct patches of water");
    require(first == frame(true, .7), "Puddle positions and ripples must repeat at frozen time");
    const auto later = frame(true, .83);
    const auto laterWet = frame(false, .83);
    std::size_t steady = 0, moving = 0;
    for (int i = 0; i < width * height; ++i) {
        const int difference = first[3*i] - wet[3*i];
        const int next = later[3*i] - laterWet[3*i];
        if (i % width < width / 2 - 20)
            require(difference == 0 && next == 0, "Sheltered asphalt must stay free of puddles");
        if (difference > 4 && difference == next) ++steady;
        if (std::abs(difference - next) > 4) ++moving;
    }
    require(moving > 100 && steady > moving, "Ripples must animate within stable puddle outlines");
    require(frame(false, .7) == wet, "Switching off puddles must keep the original wet asphalt");
    const auto drying = [&](float wetness, bool puddles, double time) {
        renderer.setRain(true, {true, false, puddles, false});
        viewer::WeatherState weather;
        weather.roadWetness = wetness;
        renderer.setWeather(weather);
        renderer.render(view, time);
        return pixels();
    };
    const auto full = drying(1, true, .7);
    require(full == drying(1, true, 1.4), "Drops and ripples must stop while roads are still wet");
    const auto pools = changed(full, drying(1, false, .7));
    const auto damp = drying(.55f, false, .7);
    const auto remaining = changed(damp, drying(.55f, true, .7));
    require(remaining > 0 && remaining < pools && changed(damp, drying(0, false, .7)) > 2000,
            "Puddles must shrink while exposed asphalt retains a damp sheen");
    renderer.setNight(true);
    const auto dark = frame(false, .5);
    require(changed(frame(true, .5), dark) > 100, "The night road pass must also show puddles");
    viewer::Renderer::checkErrors("puddles");
}

void checkRoofRunoff() {
    viewer::Model model;
    addSurface(model, "roads_asphalt", 0, 0);
    addSurface(model, "building_test_roof", -15, 4, 15);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setShadows(false);
    auto view = camera();
    view.setPosition({5, 1.7f, 0});
    view.setOrientation(180, 3);
    const auto frame = [&](bool runoff, double time) {
        renderer.setRain(true, {false, false, false, false, runoff});
        renderer.render(view, time);
        return pixels();
    };
    const auto rain = frame(false, .7);
    const auto drips = frame(true, .7);
    require(changed(rain, drips) > 30 && drips == frame(true, .7),
            "Exposed eaves must shed repeatable drops even with splashes and spray disabled");
    const auto later = frame(true, .82);
    const auto laterRain = frame(false, .82);
    int moved = 0;
    for (std::size_t i = 0; i < rain.size(); i += 3)
        if (drips[i] - rain[i] > 5 && later[i] == laterRain[i]) ++moved;
    require(moved > 10, "Runoff must fall independently of ordinary rain");
    view.setPosition({11.6f, 1.7f, 0});
    require(frame(true, .7) == frame(false, .7), "Distant eaves must stop emitting visible runoff");
    view.setOrientation(0, 0);
    view.setPosition({-15, 1.7f, 0});
    require(frame(true, .7) == frame(false, .7), "A continuous roof must not drip inside");
    viewer::Renderer::checkErrors("roof runoff");
}

void checkTireSpray() {
    viewer::Model model;
    addSurface(model, "roads_asphalt", 0, 0);
    addSurface(model, "building_test_roof", -17, 8, 15);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics);
    cars.add({0, viewer::vehiclePivotHeight, -8});
    const auto initial = cars.pose(0);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setShadows(false);
    renderer.setGroundFog(false);
    renderer.updateVehicles(cars);
    auto view = camera();
    view.setOrientation(-90, -12);
    const auto frame = [&](float speed, double time = .5, glm::vec3 offset = glm::vec3(0)) {
        auto pose = initial;
        pose.chassis.center += offset;
        for (auto& wheel : pose.wheels) wheel[3] += glm::vec4(offset, 0);
        cars.setPose(0, pose, {0, 0, -speed});
        renderer.render(view, time);
        return pixels();
    };
    require(frame(0) == frame(16), "Moving tires must add nothing to dry frames");
    renderer.setRain(true, {true, false, false, false});
    const auto primitives = [&](float speed) {
        frame(speed); // Exclude the height-map refresh after changing options.
        GLuint query, count;
        glGenQueries(1, &query);
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        renderer.render(view, .5);
        glEndQuery(GL_PRIMITIVES_GENERATED);
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &count);
        glDeleteQueries(1, &query);
        return count;
    };
    const auto baseline = primitives(16);
    const auto disabled = frame(16);
    renderer.setRain(true, {true, false, false, true});
    require(primitives(0) == baseline && primitives(16) > baseline,
            "The spray draw must be skipped when no car is moving");
    const auto stopped = frame(0);
    require(disabled == stopped && frame(1) == stopped, "Disabled, parked and creeping cars must have no spray");
    const auto fast = frame(16);
    require(changed(fast, stopped) > 400 && frame(16) == fast, "Moving tires must create repeatable spray");
    const auto later = frame(16, .6);
    const auto laterStopped = frame(0, .6);
    std::size_t moving = 0;
    for (std::size_t i = 0; i < fast.size(); i += 3)
        if (std::abs((fast[i] - stopped[i]) - (later[i] - laterStopped[i])) > 3) ++moving;
    require(moving > 100, "Spray must animate independently of the falling rain");
    const auto brightness = [&](const auto& a, const auto& b) {
        return addedBrightness(a, b, 0, width, 0, height / 2);
    };
    require(brightness(fast, stopped) > brightness(frame(5), stopped) * 2,
            "Fast tires must throw a stronger plume");
    require(brightness(fast, stopped) > brightness(frame(-16), stopped) * 2,
            "Reversing must throw spray away from a rear observer");
    for (const glm::vec3 offset : {glm::vec3(-3.5f, 0, 0), glm::vec3(0, 1, 0), glm::vec3(0, 0, -12)})
        require(frame(16, .5, offset) == frame(0, .5, offset), "Covered, airborne and distant wheels must stay clear");
    renderer.setNight(true);
    renderer.setFlashlight(false);
    const auto unlit = brightness(frame(16), frame(0));
    renderer.setFlashlight(true);
    const auto lit = brightness(frame(16), frame(0));
    require(lit > 0 && lit > unlit * 1.5, "Spray in a flashlight beam must brighten at night");
    viewer::Renderer::checkErrors("tire spray");
}

void checkSplashes() {
    viewer::Model model;
    // A translated road and an offscreen roof that covers its left half.
    // The oversized road also exercises the indexed ground capture.
    addSurface(model, "roads_dirt", -90, 14, 180);
    addSurface(model, "building_test_roof", -105, 30, 15);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setShadows(false);
    renderer.setGroundFog(false);
    auto view = camera();
    view.setPosition({-90, 15.7f, 0});
    view.setOrientation(-90, -25);
    const auto frame = [&](bool splash, double time) {
        renderer.setRain(true, {false, splash, false, false});
        renderer.render(view, time);
        return pixels();
    };
    for (auto mode : {viewer::SceneDepthMode::Conventional24, viewer::SceneDepthMode::Reversed32}) {
        if (mode == viewer::SceneDepthMode::Reversed32 && !renderer.reversedDepthSupported()) continue;
        renderer.setSceneDepthMode(mode);
        const auto plain = frame(false, .7);
        const auto splash = frame(true, .7);
        require(addedBrightness(splash, plain, 0, width/2-5, 0, height) == 0,
                "The roof must block ground impacts even when outside the view");
        require(changed(splash, plain) > 100 && addedBrightness(splash, plain, width/2+5, width, 0, height) > 0,
                "Exposed ground must show splashes");
        require(frame(true, .7) == splash, "Frozen splashes must be repeatable");
        const auto later = frame(true, .83);
        const auto laterPlain = frame(false, .83);
        std::size_t moving = 0;
        for (std::size_t i = 0; i < splash.size(); i += 3)
            if (splash[i] - plain[i] != later[i] - laterPlain[i]) ++moving;
        require(moving > 100, "The impacts themselves must animate independently of streaks");
    }
    renderer.setNight(true);
    renderer.setFlashlight(false);
    const auto splashBrightness = [&] {
        const auto plain = frame(false, .7);
        return addedBrightness(frame(true, .7), plain, width/2, width, 0, height);
    };
    const auto dim = splashBrightness();
    renderer.setRemoteFlashlights({viewer::flashlightView(view)});
    const auto lit = splashBrightness();
    require(lit > dim * 1.5 && lit > 0, "Remote beams must brighten exposed splashes as well as falling rain");
    viewer::Renderer::checkErrors("wet roads and exposed ground splashes");
}

void checkDust() {
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR);
    renderer.setShadows(false);
    renderer.resize(width, height);
    const auto view = camera();
    const auto frame = [&](double time) {
        renderer.render(view, time);
        return pixels();
    };
    const auto inactive = [&] {
        GLuint query, count;
        glGenQueries(1, &query);
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        renderer.render(view, .5);
        glEndQuery(GL_PRIMITIVES_GENERATED);
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &count);
        glDeleteQueries(1, &query);
        require(count == 0, "An inactive flashlight must submit no dust geometry");
        return pixels();
    };
    const auto day = frame(0);
    renderer.setFlashlightDust(true);
    const auto dayDust = frame(.5);
    require(changed(dayDust, day) > 10 && addedBrightness(dayDust, day, 160, 480, 80, 400) > 0,
            "The daylight beam must still illuminate dust");
    renderer.setFlashlight(false);
    require(inactive() == day, "Switching off the flashlight must remove daylight dust");
    renderer.setNight(true);
    const auto dark = inactive();
    renderer.setFlashlight(true);
    const auto dust = frame(.5);
    require(changed(dust, dark) > 30 && addedBrightness(dust, dark, 160, 480, 80, 400) > 0,
            "The local flashlight beam must illuminate sparse airborne motes");
    require(addedBrightness(dust, dark, 0, 45, 0, height) == 0 &&
            addedBrightness(dust, dark, width-45, width, 0, height) == 0,
            "Dust outside the flashlight cone must remain invisible");
    require(changed(frame(1.5), dust) > 30 && frame(.5) == dust,
            "Dust must drift and follow frozen animation time");
    renderer.setFlashlightDust(false);
    require(inactive() == dark, "Disabling dust must remove the particle draw");
    viewer::Renderer::checkErrors("flashlight dust");
}

void checkState() {
    viewer::Renderer target(viewer::Model{}, VIEWER_SHADER_DIR);
    target.setShadows(false);
    target.resize(width, height);
    target.render(camera());
    int refreshes = 0;
    viewer::RainRenderer rain(VIEWER_SHADER_DIR, [&](const viewer::VisibilityBounds&, GLint, GLint) {
        ++refreshes;
        return false;
    });
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glActiveTexture(GL_TEXTURE2);
    GLint framebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    glViewport(1, 2, width - 3, height - 4);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ONE_MINUS_SRC_ALPHA, GL_SRC_ALPHA, GL_ONE, GL_ZERO);
    glBlendEquationSeparate(GL_FUNC_REVERSE_SUBTRACT, GL_FUNC_SUBTRACT);
    rain.draw(camera(), static_cast<float>(width) / height, 0, false, viewer::NightLighting{}, {});
    auto nearby = camera();
    nearby.move(1, 0, 0, .1f, false);
    rain.draw(nearby, static_cast<float>(width) / height, 1, false, viewer::NightLighting{}, {});
    require(refreshes == 1, "Nearby rain frames must reuse the shelter map");
    GLint actual = 0;
    GLboolean depthWrite = GL_FALSE;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &actual);
    require(actual == framebuffer, "Rain must restore the scene framebuffer");
    std::array<GLint, 4> viewport;
    glGetIntegerv(GL_VIEWPORT, viewport.data());
    require(viewport == std::array<GLint, 4>{1, 2, width - 3, height - 4}, "Rain must restore the viewport");
    glGetIntegerv(GL_ACTIVE_TEXTURE, &actual);
    require(actual == GL_TEXTURE2, "Rain must restore the active texture unit");
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &actual);
    require(static_cast<GLuint>(actual) == texture, "Rain must restore the scene texture");
    glDeleteTextures(1, &texture);
    glGetIntegerv(GL_CURRENT_PROGRAM, &actual);
    require(actual == program, "Rain must restore the active shader program");
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &actual);
    require(static_cast<GLuint>(actual) == vao, "Rain must restore the active VAO");
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    require(depthWrite && !glIsEnabled(GL_DEPTH_TEST) && glIsEnabled(GL_BLEND) && glIsEnabled(GL_CULL_FACE),
            "Rain must restore depth, blend, and culling enables");
    const std::array<std::array<GLenum, 2>, 6> expected{{
        {{GL_BLEND_SRC_RGB, GL_ONE_MINUS_SRC_ALPHA}}, {{GL_BLEND_DST_RGB, GL_SRC_ALPHA}},
        {{GL_BLEND_SRC_ALPHA, GL_ONE}}, {{GL_BLEND_DST_ALPHA, GL_ZERO}},
        {{GL_BLEND_EQUATION_RGB, GL_FUNC_REVERSE_SUBTRACT}}, {{GL_BLEND_EQUATION_ALPHA, GL_FUNC_SUBTRACT}}
    }};
    for (const auto value : expected) {
        glGetIntegerv(value[0], &actual);
        require(static_cast<GLenum>(actual) == value[1], "Rain must restore blend factors and equations");
    }
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &vao);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    viewer::Renderer::checkErrors("rain state restoration");
}
} // namespace

int main() {
    if (!glfwInit()) { std::cout << "SKIP: no display\n"; return 77; }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width, height, "Rain regression", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        viewer::initializeOpenGL();
        checkRain();
        checkRainBeams();
        checkOcclusion();
        checkShelter();
        checkWetAsphalt();
        checkPuddles();
        checkRoofRunoff();
        checkTireSpray();
        checkSplashes();
        checkDust();
        checkState();
        std::cout << "Rain rendering tests passed (" << glGetString(GL_RENDERER) << ")\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
