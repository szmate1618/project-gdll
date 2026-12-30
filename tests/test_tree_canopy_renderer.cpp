#include "renderer.hpp"
#include "physics_world.hpp"
#include "vehicle_layer.hpp"

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
constexpr int width = 640, height = 480;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

viewer::Model card() {
    viewer::Model model;
    viewer::Material material;
    material.baseColor = {.35f,.35f,.35f,1};
    material.doubleSided = true;
    material.unlit = true;
    material.alphaMode = "MASK";
    model.materials = {material};
    viewer::Primitive mesh;
    mesh.material = 0;
    for (auto position : {glm::vec3(-3,0,0), glm::vec3(3,0,0), glm::vec3(3,12,0), glm::vec3(-3,12,0)}) {
        viewer::Vertex vertex;
        vertex.position = position;
        vertex.normal = {0,0,1};
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = {0,1,2,0,2,3};
    model.primitives = {mesh};
    // Include an asset-node translation, and compensate it in the instances.
    model.draws = {{0,glm::translate(glm::mat4(1), {1,0,0}),"card"}};
    return model;
}

glm::vec3 sample(const viewer::Camera& camera, glm::vec3 point) {
    const auto clip = camera.projection(float(width) / height) * camera.view() * glm::vec4(point,1);
    const glm::vec2 screen = (glm::vec2(clip) / clip.w * .5f + .5f) * glm::vec2(width,height);
    const int x = static_cast<int>(screen.x), y = static_cast<int>(screen.y);
    require(x >= 0 && x < width && y >= 0 && y < height, "Canopy sample outside viewport");
    std::array<unsigned char,3> pixel{};
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(x,y,1,1,GL_RGB,GL_UNSIGNED_BYTE,pixel.data());
    return {pixel[0], pixel[1], pixel[2]};
}

float brightness(const viewer::Camera& camera, glm::vec3 point) {
    const auto rgb = sample(camera, point);
    return (rgb.r + rgb.g + rgb.b) / 3.f;
}

void checkExposedCrown(const viewer::TreeLayer& source, const viewer::Camera& camera) {
    // A single flat-colour card has no neighbours to cast canopy shade.
    viewer::TreeLayer tree;
    tree.assets.push_back(source.assets.front());
    tree.instances.push_back(source.instances.front());
    tree.assets.front().model.materials.front().baseColor = {.045f, .08f, .045f, 1};
    viewer::Renderer renderer({}, VIEWER_SHADER_DIR, &tree);
    renderer.resize(width, height);
    renderer.setSky(true);
    renderer.setGroundFog(false);
    renderer.setHaze(false);
    renderer.setFlashlight(false);
    renderer.setShadows(false);
    const glm::vec3 lower(0, 3, -24), upper(0, 11, -24);
    for (double hour : {12., 0.}) {
        renderer.setDayNightLighting(viewer::dayNightLighting(hour));
        renderer.setTreeCanopyShading(false);
        renderer.render(camera);
        const auto plain = sample(camera, upper);
        require(plain == sample(camera, lower), "Canopy switch must disable the crown gradient");
        renderer.setTreeCanopyShading(true);
        renderer.render(camera);
        const auto top = sample(camera, upper), base = sample(camera, lower);
        if (hour == 12.) {
            // The common shade grade already favours blue on this dark
            // material. Measure the colour of the added crown light.
            const auto gain = top - plain;
            require(gain.r > 10 && gain.g > 10 && gain.r > gain.b + 10 && top.r > top.b,
                    "Exposed leaves need warm light at the top even without neighbours");
            require(base.b > plain.b + 10 && base.r < plain.r && base.b > base.r + 10,
                    "Lower branches must stay cool beneath the warm crown");
        } else {
            require(top == plain && base == plain, "Overhead daylight must fade out at night");
            const auto horizon = sample(camera, {6, 6, -24});
            require(base.g + 4 < horizon.g && base.b + 4 < horizon.b,
                    "An unlit crown should silhouette against the night horizon");
        }
    }
    viewer::Renderer::checkErrors("exposed crown");
}

viewer::TreeLayer texturedTree(const viewer::TreeLayer& source) {
    // Narrow stripes disappear in the coarser mip. A transparent gap in
    // the middle must still follow the original mask at every setting.
    viewer::TreeLayer tree;
    tree.assets.push_back(source.assets.front());
    tree.instances.push_back(source.instances.front());
    auto& asset = tree.assets.front().model;
    for (auto& vertex : asset.primitives.front().vertices)
        vertex.uv = {vertex.position.x / 6.f + .5f, vertex.position.y / 12.f};
    viewer::ImageData leaves;
    leaves.width = 128;
    leaves.height = 256;
    for (int y = 0; y < leaves.height; ++y) {
        for (int x = 0; x < leaves.width; ++x) {
            const unsigned char value = x % 2 ? 80 : 160;
            const unsigned char alpha = (x >= 60 && x < 68) ? 0 : 255;
            leaves.rgba.insert(leaves.rgba.end(), {value, value, value, alpha});
        }
    }
    asset.images.push_back(std::move(leaves));
    asset.textures.emplace_back().image = 0;
    asset.materials.front().baseColorTexture = 0;
    return tree;
}

void checkDetailLevels(const viewer::TreeLayer& source, const viewer::Camera& camera) {
    const auto tree = texturedTree(source);
    const viewer::Model town;
    viewer::Renderer renderer(town, VIEWER_SHADER_DIR, &tree);
    renderer.resize(width, height);
    renderer.setSky(true);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setFlashlight(false);
    renderer.setDayNightLighting(viewer::dayNightLighting(12));

    using viewer::CosmeticDetail;
    std::vector<float> mask;
    const auto draw = [&](CosmeticDetail detail) {
        renderer.setCosmeticDetail(detail, town);
        renderer.render(camera);
        std::vector<unsigned char> rgb(width * height * 3);
        std::vector<float> depth(width * height);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
        glReadPixels(0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
        if (mask.empty()) {
            mask = depth;
            const int center = width * (height / 2) + width / 2;
            require(mask[center] == mask.front() && mask[center - 20] != mask.front(),
                    "Expected the sky between two leaf clusters");
        }
        require(depth == mask, "Cosmetic detail changed the leaf mask or depth");
        return rgb;
    };
    const auto off = draw(CosmeticDetail::Off);
    const auto low = draw(CosmeticDetail::Low);
    const auto cached = draw(CosmeticDetail::Cached);
    const auto full = draw(CosmeticDetail::Full);
    require(off != low && low != cached && cached != full, "A canopy detail level had no effect");
    require(draw(CosmeticDetail::Cached) == cached, "Switching back to Cached left stale foliage");
    renderer.setTreeCanopyShading(false);
    require(draw(CosmeticDetail::Full) == off, "An isolated card retained crown lighting with shading disabled");
    viewer::Renderer::checkErrors("canopy detail levels");
}

void checkDaylightTrees(const viewer::TreeLayer& source, viewer::Camera camera) {
    using viewer::CosmeticDetail;
    const auto tree = texturedTree(source);
    const viewer::Model town;
    viewer::VehicleConfig car;
    car.id = "toyota_corolla_1999"; // Has fitted brake and reversing lamps.
    viewer::VehicleLayer cars(std::make_shared<viewer::PhysicsWorld>(), {car});
    viewer::Renderer renderer(town, VIEWER_SHADER_DIR, &tree);
    renderer.resize(width, height);
    renderer.setSky(true, true);
    renderer.setDayNightLighting(viewer::dayNightLighting(12));
    renderer.setFlashlightDust(false);
    renderer.setFlashlightShadows(true);
    renderer.setShadows(true);
    camera.setPosition({0,6,-14});
    const auto draw = [&](bool specialized) {
        renderer.render(camera);
        require(renderer.sceneStats().daylightTrees == specialized, "Wrong daylight tree program");
        require(renderer.treeStats().visible == 1, "Missing daylight tree");
    };
    // A point light far outside the scene forces the general tree shader
    // while leaving the card's illumination and mask unchanged.
    std::vector<unsigned char> rgb(width * height * 3), reference(rgb.size());
    std::vector<float> depth(width * height), referenceDepth(depth.size());
    const auto compare = [&](bool enabled) {
        renderer.setFlashlight(enabled);
        renderer.setExplosionLights({{{0,6,1000}, glm::vec3(2), 1}});
        draw(false);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, reference.data());
        glReadPixels(0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, referenceDepth.data());
        renderer.setExplosionLights({});
        draw(true);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
        glReadPixels(0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
        require(depth == referenceDepth, "Daylight trees changed the depth mask");
        for (std::size_t i = 0; i < rgb.size(); ++i)
            require(std::abs(rgb[i] - reference[i]) <= 1, "Daylight trees changed the colour");
        return brightness(camera, {1,6,-24});
    };
    for (auto detail : {CosmeticDetail::Off, CosmeticDetail::Low, CosmeticDetail::Cached, CosmeticDetail::Full}) {
        renderer.setCosmeticDetail(detail, town);
        const float ambient = compare(false);
        require(compare(true) > ambient + 2, "Daylight trees lost the local flashlight");
        require(renderer.sceneStats().clearDayTrees, "Local flashlight disabled the clear daylight program");
    }
    // The shared daylight program must pick up detail changes immediately.
    viewer::WeatherState weather;
    weather.clouds = 1.f;
    weather.overcast = .5f;
    renderer.setWeather(weather);
    for (auto detail : {CosmeticDetail::Off, CosmeticDetail::Low, CosmeticDetail::Cached, CosmeticDetail::Full}) {
        renderer.setCosmeticDetail(detail, town);
        compare(false);
        require(!renderer.sceneStats().clearDayTrees, "Overcast used the clear sky colour");
    }
    renderer.setWeather({});
    // Check an immediate change back from Full and the canopy toggle.
    renderer.setCosmeticDetail(CosmeticDetail::Cached, town);
    renderer.setTreeCanopyShading(false);
    compare(false);
    renderer.setTreeCanopyShading(true);
    renderer.setCosmeticDetail(CosmeticDetail::Off, town);
    const float ambient = compare(false);
    renderer.setRemoteFlashlights({viewer::flashlightView(camera.aimed({0,0,1}))});
    require(compare(false) == ambient, "Remote flashlight lit a tree behind it");
    require(!renderer.sceneStats().clearDayTrees, "Remote lights used the single flashlight program");
    renderer.setRemoteFlashlights({viewer::flashlightView(camera)});
    require(compare(false) > ambient + 2, "Daylight trees lost the remote flashlight");
    renderer.setRemoteFlashlights({});
    renderer.setMuzzleFlash({{1,6,-23}, glm::vec3(2), 5});
    require(compare(false) > ambient + 30, "Daylight trees lost muzzle lighting");
    renderer.setMuzzleFlash({});
    draw(true);
    renderer.setExplosionLights({{{1,6,-23}, glm::vec3(2), 5}});
    draw(false);
    renderer.setExplosionLights({});
    weather.overcast = 0.f;
    renderer.setCosmeticDetail(CosmeticDetail::Cached, town);
    renderer.setWeather(weather);
    compare(false);
    require(renderer.sceneStats().clearDayTrees, "Scattered clouds disabled the clear daylight program");
    weather.mist = .7f;
    renderer.setWeather(weather);
    compare(false);
    renderer.setCosmeticDetail(CosmeticDetail::Low, town);
    weather.mist = 0.f;
    weather.rain = .5f;
    renderer.setWeather(weather);
    compare(true);
    require(!renderer.sceneStats().clearDayTrees, "Rain used the clear daylight program");
    renderer.setWeather({});
    renderer.setCosmeticDetail(CosmeticDetail::Off, town);
    renderer.setGroundFog(false);
    draw(false);
    renderer.setGroundFog(true);
    viewer::Atmosphere air;
    air.groundFog.startDistance = 5.f;
    renderer.setAtmosphere(air);
    draw(false);
    renderer.setAtmosphere({});
    draw(true);
    renderer.setSky(false);
    draw(false);
    renderer.setSky(true, true);
    // The driver's car is behind the camera. Only its beams reach the tree.
    // A second car's short-range lamp is visible off to the side.
    cars.add({0, 6, -11.5f});
    cars.add({4, 6, -20});
    renderer.updateVehicles(cars, 0);
    const float headlights = compare(false);
    require(headlights > ambient + 2, "Daylight trees lost the first headlight pair");
    require(renderer.sceneStats().clearDayTrees, "One car disabled the clear daylight program");
    renderer.updateVehicles(cars, 0, {1});
    require(std::abs(compare(false) - headlights) <= 1,
            "Extra vehicle changed the first headlight pair");
    require(!renderer.sceneStats().clearDayTrees, "Multiple cars used the single beam program");
    // Bring its beam into range without blocking the sampled leaf.
    auto pose = cars.pose(1);
    pose.chassis.center = {1.95f, 6, -21.15f};
    cars.setPose(1, pose, {});
    require(compare(false) > headlights + 2, "Daylight trees lost the second headlight pair");
    // Put the second car just beyond the card, facing away from it.
    pose.chassis.center = {0, 6, -24.5f - car.dimensions.z * .5f};
    cars.setPose(1, pose, {});
    draw(true);
    const auto unbraked = sample(camera, {1,6,-24});
    pose.brakeLights = true;
    cars.setPose(1, pose, {});
    const float braking = compare(false);
    const auto brakeLight = sample(camera, {1,6,-24});
    require(brakeLight.r > unbraked.r + 1 && std::abs(brakeLight.b - unbraked.b) <= 1,
            "Daylight trees lost the red brake light");
    pose.reverseLights = true;
    cars.setPose(1, pose, {});
    require(compare(false) > braking + 2, "Daylight trees lost reversing lights");
    renderer.updateVehicles(cars, 0);
    require(compare(false) == headlights, "Stale second car lights on the tree");
    renderer.setDayNightLighting(viewer::dayNightLighting(0));
    draw(false);

    viewer::Renderer::checkErrors("daylight trees");
}

void checkTreeMaterialFallback(const viewer::TreeLayer& source, const viewer::Camera& camera) {
    const viewer::Model town;
    const auto check = [&](const viewer::TreeLayer& layer) {
        viewer::Renderer other(town, VIEWER_SHADER_DIR, &layer);
        other.resize(width, height);
        other.setSky(true);
        other.setDayNightLighting(viewer::dayNightLighting(12));
        using viewer::CosmeticDetail;
        for (auto detail : {CosmeticDetail::Off, CosmeticDetail::Low, CosmeticDetail::Cached, CosmeticDetail::Full}) {
            other.setCosmeticDetail(detail, town);
            other.render(camera);
            require(!other.sceneStats().daylightTrees, "Unsupported tree material used a fixed texture mask");
        }
    };
    check(source); // Untextured.
    auto varyingMask = texturedTree(source);
    varyingMask.assets.front().model.materials.front().minifiedAlphaCutoff = .25f;
    check(varyingMask);
    viewer::Renderer::checkErrors("tree material fallback");
}

void checkWind(const viewer::TreeLayer& source, const viewer::Camera& camera) {
    viewer::TreeLayer trees;
    trees.assets.push_back(source.assets.front());
    trees.instances.push_back(source.instances.front());
    // Compare the left edge of an isolated tree at its foot and crown.
    const auto edge = [](int y) {
        // The night sky and the card can have identical red values.
        std::array<std::array<unsigned char, 3>, width> row{};
        glReadPixels(0, y, width, 1, GL_RGB, GL_UNSIGNED_BYTE, row.data());
        for (int x = 1; x < width; ++x)
            if (row[x] != row.front()) return x;
        throw std::runtime_error("Missing tree silhouette");
    };
    const auto row = [&](float y) {
        auto clip = camera.projection(float(width) / height) * camera.view() * glm::vec4(0, y, -24, 1);
        return int((clip.y / clip.w * .5f + .5f) * height);
    };
    for (bool wind : {false, true}) {
        viewer::Renderer renderer({}, VIEWER_SHADER_DIR, &trees, nullptr, nullptr, nullptr, wind);
        renderer.resize(width, height);
        renderer.setHaze(false);
        renderer.setGroundFog(false);
        renderer.setTreeCanopyShading(false);
        renderer.setFlashlight(false);
        renderer.setShadows(true);
        const auto silhouette = [&](double seconds) {
            renderer.render(camera, seconds);
            require(renderer.treeStats().drawCalls == 1, "Wind split a tree batch");
            return glm::ivec2(edge(row(.25f)), edge(row(11.5f)));
        };
        for (bool night : {false, true}) {
            renderer.setNight(night);
            const auto first = silhouette(0);
            const auto next = silhouette(2);
            require(std::abs(first.x - next.x) <= 1, "Wind moved the tree root");
            require(wind ? std::abs(first.y - next.y) >= 3 : first == next,
                    "Unexpected tree crown motion");
            require(silhouette(0) == first, "Wind changed at a fixed animation time");
        }
        auto distant = camera;
        distant.setPosition({0, 6, 90});
        renderer.setNight(false);
        renderer.render(distant, 0);
        const int still = edge(height / 2);
        renderer.render(distant, 2);
        require(still == edge(height / 2), "Distant trees must remain still");
    }
    viewer::Renderer::checkErrors("tree wind");
}

void checkGroundAndRoof() {
    // Sample the same X/Z at two heights, with a clump of trees behind it.
    // Both planes face the sky. Only the lower one is under the crowns.
    viewer::Model model;
    model.materials.emplace_back();
    viewer::Primitive plane;
    plane.material = 0;
    plane.vertices = {{{-4,0,4},{0,1,0}}, {{4,0,4},{0,1,0}}, {{4,0,-4},{0,1,0}}, {{-4,0,-4},{0,1,0}}};
    plane.indices = {0,1,2,0,2,3};
    model.primitives.push_back(plane);
    model.draws = {{0,glm::mat4(1),"terrain"}, {0,glm::translate(glm::mat4(1),{0,15,0}),"roof"}};
    viewer::TreeLayer trees;
    trees.assets.push_back({"card",{},card()});
    for (float x : {-2.f,0.f,2.f}) for (float z : {-2.f,-3.f}) {
        viewer::TreeInstance tree;
        tree.transform = glm::translate(glm::mat4(1), {x,0,z});
        tree.boundsMin = {x-2,0,z-.01f};
        tree.boundsMax = {x+4,12,z+.01f};
        tree.dimensions = {10,12,10};
        trees.instances.push_back(tree);
    }
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR, &trees);
    renderer.resize(width,height);
    renderer.setSky(true);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setShadows(false);
    renderer.setFlashlight(false);
    renderer.setCosmeticDetail(viewer::CosmeticDetail::Off, model);
    const auto draw = [&](float y, bool canopy) {
        viewer::Camera camera;
        camera.setPosition({0,6+y,5});
        camera = camera.aimed({0,-6,-5});
        renderer.setTreeCanopyShading(canopy);
        renderer.render(camera);
        return brightness(camera, {0,y,0});
    };
    auto overcast = viewer::dayNightLighting(12);
    viewer::WeatherOptions{}.at(115).applyLighting(overcast, 115, false);
    renderer.setDayNightLighting(overcast);
    for (bool deferred : {false,true}) {
        renderer.setSurfaceBuffer(deferred);
        require(draw(0,true) + 18 < draw(0,false), "Overcast forest floor lost canopy shade");
        require(draw(15,true) == draw(15,false), "Canopy darkened a rooftop above the trees");
    }
    auto night = viewer::dayNightLighting(0);
    viewer::DarkAdaptation eyes;
    eyes.apply(night, 25, false, {}, {});
    renderer.setDayNightLighting(night);
    const float base = draw(0,false);
    require(draw(0,true) == base, "Canopy attenuated base night or dark adaptation");
    viewer::applyMoonlight(night, {});
    renderer.setDayNightLighting(night);
    const float moon = draw(0,true);
    require(moon > base && moon + 12 < draw(0,false), "Full moon should leave a dim, readable forest floor");
    require(draw(15,true) == draw(15,false), "Canopy darkened a moonlit roof");
    renderer.setFlashlight(true);
    require(draw(0,true) > moon + 70, "Canopy blocked the flashlight in a moonlit forest");
    viewer::Renderer::checkErrors("canopy heights and moonlight");
}

void checkRendering(const std::string& capture) {
    viewer::TreeLayer trees;
    trees.assets.push_back({"card",{},card()});
    for (auto position : {glm::vec3(0,0,-24), glm::vec3(-8,0,-26), glm::vec3(8,0,-26),
                          glm::vec3(-8,0,-36), glm::vec3(8,0,-36), glm::vec3(0,0,-36)}) {
        viewer::TreeInstance instance;
        instance.transform = glm::translate(glm::mat4(1), position + glm::vec3(1,0,0));
        instance.transform[0].x = -1;
        instance.transform[2].x = .2f;
        instance.boundsMin = position + glm::vec3(-3,0,-.01f);
        instance.boundsMax = position + glm::vec3(3,12,.01f);
        instance.dimensions = {10,12,10};
        trees.instances.push_back(instance);
    }
    // A nearby unlit town card must not inherit the last tree's shading state.
    auto town = card();
    town.draws[0].transform = glm::translate(glm::mat4(1), {-14,0,-24});
    viewer::Renderer renderer(town, VIEWER_SHADER_DIR, &trees);
    renderer.resize(width,height);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setShadows(false);
    viewer::Camera camera;
    camera.setPosition({0,6,0});
    camera.look(0,200); // Level the default -20 degree pitch.
    const glm::vec3 lower(0,2.5f,-24), upper(0,11,-24), townPoint(-14,6,-24);
    renderer.setTreeCanopyShading(false);
    renderer.render(camera);
    const float baseline = brightness(camera,lower);
    const float townBaseline = brightness(camera,townPoint);
    const auto stats = renderer.treeStats();
    if (!capture.empty()) renderer.writeScreenshot(capture + ".off.ppm");
    renderer.setTreeCanopyShading(true);
    renderer.render(camera);
    const float dark = brightness(camera,lower);
    const float crown = brightness(camera,upper);
    require(baseline - dark > 20 && crown - dark > 20 && std::abs(crown - baseline) < 8,
            "Canopy shade did not darken lower foliage while preserving exposed crowns");
    require(renderer.treeStats().visible == stats.visible && renderer.treeStats().drawCalls == stats.drawCalls &&
            stats.drawCalls == 1, "Canopy shade split an asset batch or changed visibility");
    require(std::abs(brightness(camera,townPoint) - townBaseline) < 2,
            "Tree shading leaked into an unlit town material");
    if (!capture.empty()) renderer.writeScreenshot(capture + ".on.ppm");
    renderer.setTreeCulling(false);
    renderer.render(camera);
    require(std::abs(brightness(camera,lower) - dark) < 2 && renderer.treeStats().drawCalls == 1,
            "Culling bypass changed canopy cover or instancing");
    renderer.setShadows(true);
    renderer.render(camera);
    require(std::abs(brightness(camera,lower) - dark) < 2,
            "Shadow-pass instance uploads corrupted canopy data");
    renderer.setExplosionLights({{lower + glm::vec3(0,0,-1), glm::vec3(2), 5}});
    renderer.render(camera);
    require(brightness(camera, lower) > dark + 30, "Daylight trees ignored a nearby point light");
    renderer.setExplosionLights({});
    renderer.setMuzzleFlash({lower + glm::vec3(0,0,-1), glm::vec3(2), 5});
    renderer.render(camera);
    require(brightness(camera, lower) > dark + 30, "Daylight trees ignored the muzzle flash");
    renderer.setMuzzleFlash({});
    renderer.render(camera);
    require(std::abs(brightness(camera, lower) - dark) < 2,
            "Restoring daylight trees changed the canopy or retained a point light");
    renderer.setNight(true);
    renderer.render(camera);
    const float night = brightness(camera,lower);
    renderer.setTreeCanopyShading(false);
    renderer.render(camera);
    require(std::abs(brightness(camera,lower) - night) < 2, "Canopy shade reduced nighttime flashlight illumination");

    // A light behind the double-sided card still illuminates its front.
    // Change the light between frames to exercise the tree program's uniforms.
    renderer.setFlashlight(false);
    renderer.render(camera);
    const float ambient = brightness(camera, lower);
    renderer.setExplosionLights({{lower + glm::vec3(0,0,-1), glm::vec3(2), 5}});
    renderer.render(camera);
    require(brightness(camera, lower) > ambient + 80, "Trees lost omnidirectional point lighting");
    renderer.setExplosionLights({});
    renderer.render(camera);
    require(std::abs(brightness(camera, lower) - ambient) < 2, "Trees retained a removed light");
    auto fullMoon = viewer::dayNightLighting(0);
    viewer::applyMoonlight(fullMoon, {});
    renderer.setDayNightLighting(fullMoon);
    renderer.render(camera);
    const float moon = brightness(camera, lower);
    renderer.setTreeCanopyShading(true);
    renderer.render(camera);
    require(brightness(camera,lower) + 3 < moon && brightness(camera,upper) > brightness(camera,lower) + 3,
            "Moonlit crowns must remain exposed above shaded lower foliage");
    renderer.setFlashlight(true);

    // At twilight, compare flashlight increments in linear RGB, before sRGB
    // encoding. The same beam must be added to shaded and unshaded trees.
    auto twilight = viewer::dayNightLighting(12);
    twilight.unlitColor = {.15f,.15f,.15f};
    twilight.nightBlend = .5f;
    renderer.setShadows(false);
    const auto linear = [](float srgb) {
        const float value = srgb / 255;
        return value <= .04045f ? value / 12.92f : std::pow((value + .055f) / 1.055f, 2.4f);
    };
    float beam[2]{};
    for (int shading = 0; shading < 2; ++shading) {
        renderer.setTreeCanopyShading(shading != 0);
        camera.setPosition({0,2.5f,0});
        renderer.setDayNightLighting(twilight);
        renderer.render(camera);
        const float lit = linear(brightness(camera,lower));
        // Move the beam off the sample while keeping it visible.
        camera.look(300,0);
        renderer.render(camera);
        const float unlit = linear(brightness(camera,lower));
        beam[shading] = lit - unlit;
        camera.look(-300,0);
    }
    require(beam[0] > .03f && std::abs(beam[0] - beam[1]) < .01f,
            "Canopy shade multiplied the flashlight contribution at twilight");
    viewer::Renderer::checkErrors("tree canopy regression");
    camera.setPosition({0,6,0});
    checkExposedCrown(trees, camera);
    checkDetailLevels(trees, camera);
    checkDaylightTrees(trees, camera);
    checkTreeMaterialFallback(trees, camera);
    checkWind(trees, camera);
    checkGroundAndRoof();
}
} // namespace

int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width,height,"canopy regression",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        checkRendering(argc > 1 ? argv[1] : "");
        std::cout << "Tree canopy shading, batching and flashlight regressions passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
