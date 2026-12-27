#include "collision_world.hpp"
#include "interior_fixture.hpp"
#include "ground_effect_grid.hpp"
#include "renderer.hpp"

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
constexpr int width = 640, height = 480;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

viewer::Model card(glm::vec3 color, bool masked = false) {
    viewer::Model model;
    viewer::Material material;
    material.unlit = true;
    material.doubleSided = true;
    if (masked) {
        material.alphaMode = "MASK";
        material.baseColorTexture = 0;
        viewer::ImageData image;
        image.width = 2;
        image.height = 1;
        image.rgba = {255, 255, 255, 0, 255, 255, 255, 255};
        model.images.push_back(image);
        viewer::Texture texture;
        texture.image = 0;
        texture.minFilter = GL_NEAREST;
        texture.magFilter = GL_NEAREST;
        model.textures.push_back(texture);
    }
    model.materials.push_back(material);
    viewer::Primitive primitive;
    primitive.material = 0;
    const std::array<glm::vec2, 4> corners{{{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}}};
    for (const auto corner : corners) {
        viewer::Vertex vertex;
        vertex.position = glm::vec3(corner, 0);
        vertex.normal = {0, 0, 1};
        vertex.color = glm::vec4(color, 1);
        vertex.uv = corner + glm::vec2(0.5f);
        primitive.vertices.push_back(vertex);
    }
    primitive.indices = {0, 1, 2, 0, 2, 3};
    model.primitives.push_back(primitive);
    model.draws.push_back({0, glm::mat4(1), "haze-card"});
    return model;
}

glm::mat4 transform(float distance, float eyeHeight = 1.7f) {
    return glm::scale(glm::translate(glm::mat4(1), {0, eyeHeight, -distance}),
                      {distance * 0.2f, distance * 0.2f, 1});
}

glm::vec3 pixel(int x, int y) {
    std::array<unsigned char, 3> rgb{};
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(x, y, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    return {rgb[0], rgb[1], rgb[2]};
}

viewer::Camera camera(float eyeHeight = 1.7f) {
    viewer::Camera result;
    result.setPosition({0, eyeHeight, 0});
    result.look(0, 200);
    return result;
}

enum class Layer { Scene, Trees, Zombies };

glm::vec3 renderCard(Layer kind, float distance, bool haze, bool groundFog = false,
                     float eyeHeight = 1.7f, bool night = false, std::optional<double> hour = {}) {
    const bool masked = kind == Layer::Trees;
    auto model = card({1, 0, 0}, masked);
    viewer::TreeLayer trees;
    viewer::ZombieLayer zombies;
    if (kind == Layer::Scene) model.draws[0].transform = transform(distance, eyeHeight);
    if (kind == Layer::Trees) {
        viewer::TreeAsset asset;
        asset.model = model;
        trees.assets.push_back(asset);
        viewer::TreeInstance instance;
        instance.transform = transform(distance, eyeHeight);
        instance.boundsMin = {-distance * 0.1f, eyeHeight - distance * 0.1f, -distance};
        instance.boundsMax = {distance * 0.1f, eyeHeight + distance * 0.1f, -distance};
        trees.instances.push_back(instance);
    }
    if (kind == Layer::Zombies) {
        viewer::AnimatedModel asset;
        asset.model = model;
        asset.frameCount = 2;
        asset.duration = 1;
        viewer::AnimatedPrimitive animation;
        for (int frame = 0; frame < 2; ++frame)
            for (const auto& vertex : model.primitives[0].vertices)
                animation.frames.push_back({glm::vec4(vertex.position, 1), glm::vec4(vertex.normal, 0)});
        asset.animation.push_back(animation);
        zombies.assets.push_back(asset);
        viewer::ZombieInstance instance;
        instance.transform = transform(distance, eyeHeight);
        zombies.instances.push_back(instance);
    }
    viewer::Renderer renderer(kind == Layer::Scene ? model : viewer::Model{}, VIEWER_SHADER_DIR,
                               kind == Layer::Trees ? &trees : nullptr,
                               kind == Layer::Zombies ? &zombies : nullptr);
    // This fixture measures atmosphere at 500/5000 m, beyond the crowd cutoff.
    renderer.setZombieDistanceDetail(false);
    renderer.setShadows(false);
    renderer.setHaze(haze);
    renderer.setGroundFog(groundFog);
    renderer.setNight(night);
    // This fixture specifically checks the configurable clear-foreground gap.
    viewer::Atmosphere atmosphere;
    atmosphere.groundFog.startDistance = 12.0f;
    renderer.setAtmosphere(atmosphere);
    if (hour) renderer.setDayNightLighting(viewer::dayNightLighting(*hour, {}, {}, atmosphere));
    renderer.resize(width, height);
    renderer.render(camera(eyeHeight));
    // Sample the opaque right half. The left half of a tree card is a hole.
    const auto result = pixel(width / 2 + 20, height / 2);
    if (masked) {
        require(glm::length(pixel(width / 2 - 20, height / 2) - pixel(0, 0)) < 2,
                "Haze must not fill tree alpha-mask holes");
        GLboolean depthWrite = GL_FALSE;
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
        require(depthWrite == GL_TRUE, "Masked trees must retain depth writes");
    }
    viewer::Renderer::checkErrors("haze layer regression");
    return result;
}

void checkGroundGrid() {
    viewer::GroundEffectGrid<glm::ivec2, 1> grid;
    decltype(grid)::Instances points;
    int queries = 0;
    const auto place = [&](glm::ivec2 cell) -> std::optional<glm::ivec2> {
        ++queries;
        if (!cell.x) return std::nullopt;
        return cell;
    };
    require(grid.gather({0, 0}, points, place) == 6 && queries == 9, "Initial ground cell placement failed");
    require(grid.gather({0, 0}, points, place) == 6 && queries == 9, "Empty cells must also stay cached");
    require(grid.gather({-1, 0}, points, place) == 6 && queries == 12,
            "Moving one cell across zero should sample just one new column");
    require(grid.gather({10, -10}, points, place) == 9 && queries == 21 &&
            points.front() == glm::ivec2(9, -11) && points.back() == glm::ivec2(11, -9),
            "Teleporting must replace the entire grid without retaining stale paths");
}

void checkGroundEffects() {
    auto terrain = card({0, 0, 0});
    terrain.draws.front().name = "terrain";
    terrain.draws.front().transform = glm::scale(glm::rotate(glm::mat4(1), glm::radians(-90.f),
        glm::vec3(1, 0, 0)), glm::vec3(400));
    viewer::CollisionWorld world(terrain);
    auto backdrop = card({0, 0, 0});
    backdrop.draws.front().transform = glm::scale(glm::translate(glm::mat4(1), {0, 0, -85}), glm::vec3(350));
    GLuint query;
    glGenQueries(1, &query);
    const auto resizeDraws = [&](viewer::Renderer& scene, int w) {
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        scene.resize(w, height);
        glEndQuery(GL_PRIMITIVES_GENERATED);
        GLuint primitives;
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &primitives);
        return primitives;
    };
    viewer::Renderer renderer(backdrop, VIEWER_SHADER_DIR);
    require(resizeDraws(renderer, width) == 0, "Disabled weather submitted startup geometry");
    renderer.setShadows(false);
    renderer.setGroundFog(false);
    renderer.setHaze(false);
    auto view = camera();
    const auto capture = [&](viewer::Renderer& scene, double seconds) {
        glBeginQuery(GL_PRIMITIVES_GENERATED, query);
        scene.render(view, seconds);
        glEndQuery(GL_PRIMITIVES_GENERATED);
        GLuint primitives;
        glGetQueryObjectuiv(query, GL_QUERY_RESULT, &primitives);
        std::vector<unsigned char> red(width * height);
        glReadPixels(0, 0, width, height, GL_RED, GL_UNSIGNED_BYTE, red.data());
        return std::make_pair(primitives, red);
    };
    const auto frame = [&](double seconds) { return capture(renderer, seconds); };
    const auto readDepth = [] {
        std::vector<float> depth(width * height);
        glReadPixels(0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
        return depth;
    };
    const auto clear = frame(0);
    const auto clearDepth = readDepth();
    require(frame(5) == clear, "Disabled ground effects changed the scene");
    renderer.setFogPatches(&world);
    const auto mist = frame(0);
    require(mist.first > clear.first && mist.second != clear.second, "Missing local mist");
    require(frame(5).second != mist.second, "Fog patches did not drift");
    view.setPosition({-45, 1.7f, 19});
    frame(0);
    view = camera();
    require(frame(0) == mist, "Fog placement changed after crossing grid boundaries");
    renderer.setFogPatches(nullptr);
    require(frame(5) == clear, "Disabled patches retained geometry or altered pixels");
    viewer::CollisionWorld empty(viewer::Model{});
    renderer.setFogPatches(&empty);
    require(frame(0) == clear, "Fog appeared without supporting terrain");
    renderer.setFogPatches(nullptr);
    renderer.setWindDebris(&world);
    const auto debris = frame(0);
    require(debris.first > clear.first && debris.second != clear.second, "No wind-blown debris on outdoor terrain");
    require(readDepth() == clearDepth, "Debris and contact shadows must preserve scene depth");
    require(frame(.4).second != debris.second, "Debris must move with animation time");
    view.setPosition({-45, 1.7f, 19});
    frame(3);
    view = camera();
    require(frame(0) == debris, "Frozen debris must stay anchored after crossing grid boundaries");
    renderer.setFogPatches(&world);
    require(frame(0).first == mist.first + debris.first - clear.first, "Fog and debris must draw together");
    renderer.setWindDebris(nullptr);
    require(frame(0) == mist, "Removing debris must preserve fog and leave no extra draws");
    renderer.setWindDebris(&world);
    renderer.setFogPatches(nullptr);
    require(frame(0) == debris, "Removing fog must preserve wind-blown debris");
    renderer.setWindDebris(nullptr);
    require(frame(.4) == clear, "Disabling debris must restore the original pixels and primitive count");
    renderer.setWindDebris(&empty);
    require(frame(0) == clear, "Debris must not draw without supporting ground");

    auto building = terrain;
    const auto floor = terrain.draws.front().transform;
    building.draws.push_back({0, floor, "building_test_walls"});
    building.draws.push_back({0, glm::translate(glm::mat4(1), {0, 4, 0}) * floor, "building_test_roof"});
    viewer::CollisionWorld enclosed(building);
    renderer.setWindDebris(&enclosed);
    require(frame(0) == clear, "Outdoor debris must skip paths inside buildings");
    renderer.setWindDebris(nullptr);
    viewer::WeatherOptions forecast;
    renderer.configureWeather(forecast, world, false, {});
    require(frame(0) == clear, "Prepared weather must skip all inactive effects");
    renderer.setWeather(forecast.at(60));
    const auto gust = frame(0);
    require(gust.first == debris.first, "Approaching wind must kick up debris before the rain");
    {
        // The game configures weather before the first scene target. Compare
        // with the renderer above, which enabled weather after allocation.
        viewer::Renderer prepared(backdrop, VIEWER_SHADER_DIR);
        prepared.setShadows(false);
        prepared.setGroundFog(false);
        prepared.setHaze(false);
        prepared.configureWeather(forecast, world, false, {});
        glDisable(GL_BLEND);
        glEnable(GL_CULL_FACE);
        glDepthMask(GL_TRUE);
        require(resizeDraws(prepared, width - 1) > 0, "Missing first-target debris draw");
        GLboolean depthWrite;
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
        require(!glIsEnabled(GL_BLEND) && glIsEnabled(GL_CULL_FACE) && depthWrite,
                "Debris preparation leaked particle state");
        require(resizeDraws(prepared, width) == 0, "Resizing repeated debris preparation");
        require(capture(prepared, 0) == clear, "Debris preparation affected calm weather");
        prepared.setWeather(forecast.at(60));
        require(capture(prepared, 0) == gust && readDepth() == clearDepth,
                "First gust changed after debris preparation");
    }
    renderer.setWeather(forecast.at(115));
    const auto storm = frame(0);
    require(storm.first > debris.first, "Peak rain must draw streaks and ground impacts");
    renderer.setWeather(forecast.at(180));
    require(frame(0).first == mist.first, "Retreating rain must leave mist");
    renderer.setWeather(forecast.at(230));
    require(frame(0) == clear, "Clearing must skip all weather draws");
    renderer.setWeather(forecast.at(115));
    require(frame(0) == storm, "Revisiting a storm must reproduce the same image");
    glDeleteQueries(1, &query);
    viewer::Renderer::checkErrors("local ground effects");
}

void checkLayers() {
    for (const auto kind : {Layer::Scene, Layer::Trees, Layer::Zombies}) {
        const auto near = renderCard(kind, 10, true);
        const auto middle = renderCard(kind, 500, true);
        const auto far = renderCard(kind, 5000, true);
        const auto disabled = renderCard(kind, 5000, false);
        require(near.r > 253 && near.g < 2 && near.b < 2, "FPS foreground must remain clear");
        require(middle.r < near.r - 10 && middle.b > near.b + 40, "Distant surfaces must acquire haze");
        require(far.r < middle.r && far.b > middle.b + 20, "Haze must increase with distance");
        const auto sky = viewer::Atmosphere{}.backgroundSrgb() * 255.0f;
        require(glm::length(far - sky) < 8, "Very distant surfaces must converge toward the sky");
        require(glm::length(disabled - near) < 2, "Disabling haze must restore material colors at distance");
    }
}

void checkOutdoorPalette() {
    // Keep screen coverage and incident light fixed. White ambient light
    // lets us isolate the palette from sun angle and shadow visibility.
    const auto sample = [](glm::vec3 color, float distance, bool sky, bool wire = false) {
        auto model = card(color, wire);
        model.materials[0].unlit = false;
        if (wire) model.materials[0].minifiedAlphaCutoff = .2f;
        model.draws[0].transform = transform(distance);
        viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
        viewer::SunLighting lighting;
        lighting.color = glm::vec3(0);
        lighting.skyAmbient = lighting.groundAmbient = glm::vec3(1);
        renderer.setLighting(lighting);
        renderer.setSky(sky);
        renderer.setShadows(false);
        renderer.setFlashlight(false);
        renderer.setGroundFog(false);
        renderer.resize(width, height);
        renderer.render(camera());
        return pixel(width/2+20, height/2);
    };
    const auto ink = sample(glm::vec3(0), 5, true);
    const auto white = sample(glm::vec3(1), 5, true);
    require(sample(glm::vec3(0), 5, false) == glm::vec3(0), "Skyless material view must keep raw black");
    require(ink.b > ink.g && ink.g > ink.r && ink.r > 0, "Outdoor shadows need a cool floor");
    require(white.r < 250 && white.r > 225 && white.r == white.b, "Bright plaster must roll off without a tint");
    const auto wire = sample(glm::vec3(1), 5, true, true);
    require(wire.r < white.r - 30 && wire.b > wire.r + 10, "Sparse metal should be cool and subdued");

    const auto middle = sample(glm::vec3(.18f), 55, true);
    const auto far = sample(glm::vec3(.18f), 220, true);
    require(far.b > middle.b + 8 && far.b > far.r + 8, "Distant air should brighten towards blue");
    const auto horizon = sample(glm::vec3(.18f), 5000, true);
    require(glm::length(horizon - viewer::Atmosphere{}.backgroundSrgb()*255.f) < 6,
            "Painted air must still meet the sky in the distance");
    viewer::Renderer::checkErrors("outdoor lighting");
}

void checkLinearBlend() {
    auto model = card({1, 1, 1});
    model.draws[0].transform = transform(100);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setShadows(false);
    renderer.setGroundFog(false);
    viewer::Atmosphere atmosphere;
    atmosphere.color = {0, 0, 0};
    atmosphere.startDistance = 0;
    atmosphere.density = 0.0069314718f; // Half-transmission distance is 100 m.
    renderer.setAtmosphere(atmosphere);
    renderer.resize(width, height);
    renderer.render(camera());
    const auto halfWhite = pixel(width / 2, height / 2);
    require(glm::all(glm::greaterThanEqual(halfWhite, glm::vec3(187))) &&
            glm::all(glm::lessThanEqual(halfWhite, glm::vec3(189))),
            "Half of linear white must encode near sRGB 188, not 128");
    // Alpha blending retains its original coverage while its RGB is hazed.
    model.materials[0].alphaMode = "BLEND";
    model.materials[0].baseColor.a = 0.5f;
    viewer::Renderer blended(model, VIEWER_SHADER_DIR);
    blended.setShadows(false);
    blended.setGroundFog(false);
    blended.setAtmosphere(atmosphere);
    blended.resize(width, height);
    blended.render(camera());
    const auto halfAlpha = pixel(width / 2, height / 2);
    require(glm::all(glm::greaterThanEqual(halfAlpha, glm::vec3(93))) &&
            glm::all(glm::lessThanEqual(halfAlpha, glm::vec3(95))),
            "Haze must preserve blended material alpha");
    viewer::Renderer::checkErrors("linear haze regression");
}

void checkLakeBed(const char* capture) {
    auto model = card({1,1,1});
    model.draws.front().transform = glm::scale(glm::translate(glm::mat4(1),{0,0,-12}),{30,30,1});
    interior_fixture::quad(model,{-10,0,-10},{-10,0,10},{10,0,10},{10,0,-10},"water_surface_lake");
    interior_fixture::quad(model,{-10,-.5f,-10},{-10,-.5f,10},{10,-.5f,10},{10,-.5f,-10},"lake_bed");
    interior_fixture::bounds(model);
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.resize(width,height);
    renderer.setShadows(false);
    renderer.setGroundFog(false);
    renderer.setDayNightLighting(viewer::dayNightLighting(16.0));
    auto eye = camera();
    eye.setOrientation(-90,0);
    eye.setPosition({0,.001f,0});
    for (auto mode : {renderer.sceneDepthMode(),viewer::SceneDepthMode::Conventional24}) {
        renderer.setSceneDepthMode(mode);
        renderer.render(eye);
        const auto close = pixel(width/2,height/10), far = pixel(width/2,height*2/5);
        require(close.r > far.r+30 && close.r < 225 && far.r < 130,
                "Waterline must haze the clipped bed by distance under both depth conventions");
        require(pixel(width/2,height*3/4).r > 250,"Waterline tinted the sky");
    }
    if (capture) renderer.writeScreenshot(std::string(capture)+"-bed.ppm");
    eye.setOrientation(-90,-65);
    renderer.render(eye);
    require(renderer.cameraAtmosphere().density == .58f,"Looking down through a clipped surface exposed a dry bed");
    viewer::Renderer::checkErrors("lake bed at the waterline");
}

void checkUnderwaterFog(const char* capture) {
    auto model = card({1, 1, 1});
    model.draws.front().transform = glm::scale(glm::translate(glm::mat4(1), {6, 3, -18}), {30, 30, 1});
    // Two disjoint water faces share a mirrored batch. The larger one slopes.
    viewer::Primitive water;
    water.material = 0;
    water.vertices = {{{0,0,0}}, {{0,0,4}}, {{4,2,0}}, {{9,0,0}}, {{9,0,2}}, {{11,0,0}}};
    water.indices = {0,1,2, 3,4,5};
    model.primitives.push_back(water);
    model.draws.push_back({1, glm::scale(glm::translate(glm::mat4(1), {10,3,-4}), {-1,1,1}), "water_surface_creek"});
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setShadows(false);
    viewer::Atmosphere air;
    air.groundFog.startDistance = 30.f;
    renderer.setAtmosphere(air);
    renderer.setDayNightLighting(viewer::dayNightLighting(16.0, {}, {}, air));
    auto eye = camera();
    eye.setOrientation(-90, 0);
    auto fogAt = [&](glm::vec3 position) {
        eye.setPosition(position);
        renderer.render(eye, 0);
        return renderer.cameraAtmosphere();
    };
    const glm::vec3 silt(.055f, .065f, .031f);
    fogAt({9,3.7f,-3});
    const auto dryPixel = pixel(width/2, height/2);
    require(dryPixel.r > 250, "Dry fog fixture must see the white card");
    fogAt({9,3.51f,-3});
    require(pixel(width/2,height/4).r < 155 && pixel(width/2,3*height/4).r > 250,
            "The clipped lake bed must be tinted before the eye goes underwater");
    fogAt({9,3.5f,-3});
    require(pixel(width/4,height/2).r < 155 && pixel(3*width/4,height/2).r > 250,
            "Waterline must follow the mirrored creek gradient");
    if (capture) renderer.writeScreenshot(capture);
    fogAt({9,3.49f,-3});
    require(pixel(width/2,height/2).r < 155 && pixel(width/2,3*height/4).r > 250,
            "Partly submerged view must preserve the air above the waterline");
    const auto shallow = fogAt({.5f,2.91f,-3.5f});
    require(shallow.density == .58f && shallow.startDistance == 0,
            "A submerged near plane must receive full water fog immediately");
    const auto submerged = fogAt({9,3.2f,-3});
    require(submerged.density == .58f && submerged.startDistance == 0 && submerged.groundFog.density == 0 &&
            glm::length(submerged.color - silt) < .0001f, "Missing submerged haze");
    require(glm::length(pixel(width/2, height/2) - submerged.backgroundSrgb() * 255.f) < 3,
            "A distant underwater surface must acquire the silt color");
    require(fogAt({9.8f,3.2f,-3}).density == air.density, "Water height must follow the creek slope");
    require(fogAt({.5f,2.7f,-3.5f}).density == submerged.density, "Missed a smaller face in the same water batch");
    require(fogAt({6.5f,2.f,-.5f}).density == air.density, "Water triangle bounds covered a dry bank");
    const auto shore = fogAt({4,2.f,-3});
    require(shore.color == air.color && shore.groundFog.density == air.groundFog.density,
            "Leaving the water footprint must restore the outdoor atmosphere");

    renderer.setDistantSceneDistance(5.f);
    renderer.setDistantSceneCache(true);
    fogAt({9,3.6f,-3});
    require(renderer.distantCacheStats().active, "Distant card must enter the scenery cache");
    fogAt({9,3.2f,-3});
    require(glm::length(pixel(width/2, height/2) - submerged.backgroundSrgb() * 255.f) < 3,
            "Submersion reused a dry scenery capture");
    fogAt({9,3.6f,-3});
    require(pixel(width/2, height/2) == dryPixel, "Surfacing reused a submerged scenery capture");
    const auto night = viewer::dayNightLighting(0);
    renderer.setDayNightLighting(night);
    const auto dark = fogAt({9,3.2f,-3});
    require(dark.color == night.fogColor && dark.density == submerged.density, "Night water picked up daylight fog");
    viewer::Renderer::checkErrors("underwater fog");
}

void checkGroundLayers() {
    for (const auto kind : {Layer::Scene, Layer::Trees, Layer::Zombies}) {
        const auto near = renderCard(kind, 10, false, true);
        const auto middle = renderCard(kind, 25, false, true);
        const auto far = renderCard(kind, 500, false, true);
        const auto above = renderCard(kind, 500, false, true, 20);
        const auto disabled = renderCard(kind, 500, false, false);
        require(near.r > 253 && near.b < 2, "Ground mist must preserve a clear FPS foreground");
        require(middle.r < near.r - 10 && middle.b > 70, "Near-ground rays must accumulate mist");
        require(far.r < middle.r && far.b > middle.b + 20, "Longer rays inside the layer must accumulate more mist");
        require(glm::length(above - disabled) < 2, "Rays wholly above the mist must remain clear");
        require(glm::length(disabled - near) < 2, "Ground fog toggle must leave distance haze independent");
    }
}

void checkGroundIntegral() {
    auto model = card({1, 1, 1});
    // Disabling camera culling lets one renderer exercise many independent
    // viewpoints of a white plane, avoiding resource churn between samples.
    model.draws[0].transform = glm::scale(glm::mat4(1), {10000, 10000, 1});
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setShadows(false);
    renderer.setHaze(false);
    renderer.setSceneCulling(false);
    renderer.resize(width, height);
    viewer::Atmosphere atmosphere;
    atmosphere.color = {0, 0, 0};
    // Keep integration boundary fixtures independent of visual defaults.
    atmosphere.groundFog.height = 6.0f;
    atmosphere.groundFog.density = 0.012f;
    // Eye/surface world heights and horizontal distance to the plane at Z=0.
    // Cross the layer in both directions, and test horizontal rays just above
    // and below each boundary. Translation must preserve the same result.
    const std::array<glm::vec3, 12> cases{{
        {1.7f, 1.7f, 100}, {1.7f, 1.70001f, 100},
        {1.7f, 1.69999f, 100}, {20, 20, 100},
        {-10, -10, 100}, {20, -10, 100}, {-10, 20, 100},
        {0, 6, 100}, {6, 0, 100}, {1.7f, 0, 100},
        {6.001f, 6.001f, 100}, {-0.001f, -0.001f, 100}
    }};
    for (const float base : {0.0f, 75.0f}) {
        atmosphere.groundFog.baseHeight = base;
        renderer.setAtmosphere(atmosphere);
        for (const auto sample : cases) {
            const glm::vec3 eye{0, sample.x + base, sample.z};
            const glm::vec3 target{0, sample.y + base, 0};
            auto view = camera();
            view.setPosition(eye);
            const auto direction = glm::normalize(target - eye);
            const float pitch = glm::degrees(std::asin(direction.y));
            view.look(0, pitch * 10.0f);
            renderer.render(view);
            // Reconstruct the center pixel's actual plane intersection, then
            // numerically integrate density independently of the GLSL formula.
            const auto inverse = glm::inverse(view.projection(static_cast<float>(width) / height) * view.view());
            auto farClip = inverse * glm::vec4(1.0f / width, 1.0f / height, 1, 1);
            const auto ray = glm::normalize(glm::vec3(farClip) / farClip.w - eye);
            const auto endpoint = eye + ray * (-eye.z / ray.z);
            const double length = glm::length(endpoint - eye);
            const double start = atmosphere.groundFog.startDistance;
            const double fogLength = std::max(length - start, 0.0);
            constexpr int steps = 20000;
            double depth = 0;
            for (int i = 0; i < steps; ++i) {
                const double distance = start + fogLength * (static_cast<double>(i) + 0.5) / steps;
                const double y = eye.y + (endpoint.y - eye.y) * distance / length;
                const double density = atmosphere.groundFog.density *
                    std::clamp(1.0 - (y - base) / atmosphere.groundFog.height, 0.0, 1.0);
                depth += density * fogLength / steps;
            }
            const double linear = std::exp(-depth);
            const double expected = (linear < 0.0031308 ? 12.92 * linear :
                1.055 * std::pow(linear, 1.0 / 2.4) - 0.055) * 255;
            const auto actual = pixel(width / 2, height / 2);
            require(glm::all(glm::lessThanEqual(glm::abs(actual - glm::vec3(expected)), glm::vec3(2))),
                    "Analytical ground fog must agree with numerical ray integration");
        }
    }
    viewer::Renderer::checkErrors("ground fog integral regression");
}

void checkNightLayers() {
    for (const auto kind : {Layer::Scene, Layer::Trees, Layer::Zombies}) {
        const auto day = renderCard(kind, 80, false);
        const auto dark = renderCard(kind, 80, false, false, 1.7f, true);
        const auto lit = renderCard(kind, 20, false, false, 1.7f, true);
        require(dark.r < day.r - 150, "Night must dim scene, tree, and zombie materials");
        require(lit.r > dark.r + 100, "The flashlight must illuminate every visible layer");
        const auto foggy = renderCard(kind, 500, true, true, 1.7f, true);
        viewer::Atmosphere atmosphere;
        atmosphere.color = viewer::NightLighting{}.fogColor;
        require(glm::length(foggy - atmosphere.backgroundSrgb() * 255.0f) < 4,
                "Night fog must converge toward the dark sky, not daylight haze");
    }
}

void checkCycleLayers() {
    for (const auto kind : {Layer::Scene, Layer::Trees, Layer::Zombies}) {
        const auto sample = [&](double hour, float distance = 80, bool fog = false) {
            return renderCard(kind, distance, fog, fog, 1.7f, false, hour);
        };
        const auto noon = sample(12);
        const auto dusk = sample(17.7);
        const auto midnight = sample(0);
        require(noon.r > dusk.r + 20 && dusk.r > midnight.r + 20,
                "The cycle must progressively dim scene, masked trees, and zombies");
        require(glm::length(sample(0) - renderCard(kind, 80, false, false, 1.7f, true)) < 2,
                "Cycle midnight must match the existing fixed-night appearance");
        require(sample(0, 20).r > midnight.r + 100,
                "Cycle night must retain the camera flashlight on every layer");
        require(glm::length(sample(17.7) - sample(17.7001)) < 2,
                "Twilight must not pop between nearby times");
        viewer::Atmosphere sky;
        sky.color = viewer::dayNightLighting(17.7).fogColor;
        require(glm::length(sample(17.7, 5000, true) - sky.backgroundSrgb() * 255.0f) < 4,
                "Cycle haze and ground fog must converge toward the same twilight sky");
    }
    viewer::Renderer sky(viewer::Model{}, VIEWER_SHADER_DIR);
    sky.resize(width, height);
    for (const auto hour : {12.0, 17.7, 0.0, 6.0}) {
        const auto lighting = viewer::dayNightLighting(hour);
        sky.setDayNightLighting(lighting);
        sky.render(camera());
        viewer::Atmosphere atmosphere;
        atmosphere.color = lighting.fogColor;
        require(glm::length(pixel(0, 0) - atmosphere.backgroundSrgb() * 255.0f) < 2,
                "Cycle sky clear color must match the fog shader color");
    }
    sky.setNight(false);
    sky.render(camera());
    require(glm::length(pixel(0, 0) - viewer::Atmosphere{}.backgroundSrgb() * 255.0f) < 2,
            "The fixed-day switch must clear cycle lighting");
    viewer::Renderer::checkErrors("cycle layer and sky regression");
}

void checkNightCone() {
    for (const bool unlit : {false, true}) {
        auto model = card({1, 1, 1});
        model.materials[0].unlit = unlit;
        model.draws[0].transform = glm::scale(glm::translate(glm::mat4(1), {0, 1.7f, -20}),
                                            {120, 120, 1});
        viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
        renderer.setHaze(false);
        renderer.setGroundFog(false);
        renderer.resize(width, height);
        auto view = camera();
        renderer.render(view);
        const auto day = pixel(width / 2, height / 2);
        renderer.setNight(true);
        renderer.render(view);
        const auto center = pixel(width / 2, height / 2);
        const auto shoulder = pixel(440, height / 2);
        const auto outside = pixel(610, height / 2);
        require(center.r > shoulder.r + 10 && shoulder.r > outside.r + 20,
                "The flashlight must have a bright center and soft cone edges");
        require(center.r > outside.r + 100, "Surfaces outside the cone must remain dark");
        renderer.setFlashlight(false);
        renderer.render(view);
        require(glm::length(pixel(width / 2, height / 2) - outside) < 2,
                "Turning the flashlight off must leave only the night ambient light");
        renderer.setDayNightLighting(viewer::dayNightLighting(12));
        renderer.render(view);
        renderer.setDayNightLighting(viewer::dayNightLighting(0));
        renderer.render(view);
        require(glm::length(pixel(width / 2, height / 2) - outside) < 2,
                "Day/night transitions must preserve the flashlight's off setting");
        renderer.setNight(true);
        renderer.setFlashlight(true);
        renderer.render(view);
        require(glm::length(pixel(width / 2, height / 2) - center) < 2,
                "Turning the flashlight back on must restore the beam");
        view.setPosition({15, 1.7f, 0});
        view.look(300, 0);
        renderer.render(view);
        require(pixel(width / 2, height / 2).r > 160,
                "The flashlight origin and direction must follow camera movement and rotation");
        view = camera();
        view.setPosition({0, 1.7f, 25}); // The plane is now 45 m away.
        renderer.render(view);
        require(pixel(width / 2, height / 2).r < 60,
                "Surfaces beyond flashlight range must retain only night ambient light");
        renderer.setNight(false);
        renderer.render(camera());
        require(glm::length(pixel(width / 2, height / 2) - day) < 2,
                "Leaving night mode must restore daylight without stale lighting state");
    }
    viewer::Renderer::checkErrors("night flashlight regression");
}

void checkEmptyCapture(bool sky) {
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setSky(sky);
    renderer.render(camera());
    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() / ("viewer-haze-empty-" + std::to_string(suffix) + ".ppm");
    bool rejected = false;
    try { renderer.writeScreenshot(path); }
    catch (const std::runtime_error& error) {
        rejected = std::string(error.what()).find("only background") != std::string::npos;
    }
    std::filesystem::remove(path);
    require(rejected, "Screenshot validation must still detect an empty hazy sky");
}
}

int main(int argc, char** argv) {
    if (!glfwInit()) { std::cout << "SKIP: no display\n"; return 77; }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width, height, "Atmosphere regression", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        checkGroundGrid();
        checkGroundEffects();
        checkLayers();
        checkOutdoorPalette();
        checkLinearBlend();
        checkUnderwaterFog(argc > 1 ? argv[1] : nullptr);
        checkLakeBed(argc > 1 ? argv[1] : nullptr);
        checkGroundLayers();
        checkGroundIntegral();
        checkNightLayers();
        checkCycleLayers();
        checkNightCone();
        checkEmptyCapture(false);
        checkEmptyCapture(true);
        std::cout << "Atmosphere rendering tests passed (" << glGetString(GL_RENDERER) << ")\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
