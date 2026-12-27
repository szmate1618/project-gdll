#include "renderer.hpp"
#include "interior_fixture.hpp"
#include "physics_world.hpp"
#include "tree_billboard_fixture.hpp"
#include "vehicle_layer.hpp"

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
constexpr int width = 256, height = 192;
using Pixel = std::array<unsigned char, 4>;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

viewer::Primitive quad(float halfWidth, float halfHeight, float z) {
    viewer::Primitive mesh;
    mesh.material = 0;
    for (const auto point : {glm::vec3(-halfWidth,-halfHeight,z), glm::vec3(halfWidth,-halfHeight,z),
                             glm::vec3(halfWidth,halfHeight,z), glm::vec3(-halfWidth,halfHeight,z)}) {
        viewer::Vertex vertex;
        vertex.position = point; vertex.normal = {0,0,1};
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = {0,1,2,0,2,3};
    return mesh;
}

viewer::AnimatedModel actorAsset(float offsetZ, glm::vec4 color) {
    viewer::AnimatedModel asset;
    asset.frameCount = 2; asset.duration = 1; asset.skeleton.resize(1);
    viewer::Material material;
    material.unlit = material.doubleSided = true;
    material.baseColor = color;
    asset.model.materials.push_back(material);
    auto mesh = quad(8,4,offsetZ);
    viewer::AnimatedPrimitive animation;
    for (int frame = 0; frame < 2; ++frame)
        for (const auto& vertex : mesh.vertices)
            animation.frames.push_back({glm::vec4(vertex.position,1),glm::vec4(vertex.normal,0)});
    asset.model.primitives.push_back(std::move(mesh));
    asset.animation.push_back(std::move(animation));
    asset.model.boundsMin = {-8,-4,offsetZ}; asset.model.boundsMax = {8,4,offsetZ};
    return asset;
}

viewer::Model backgroundModel() {
    viewer::Model model;
    viewer::Material material;
    material.unlit = material.doubleSided = true;
    material.baseColor = {.01f,.12f,.8f,1};
    model.materials.push_back(material);
    model.primitives.push_back(quad(10000,10000,-5000));
    model.draws.push_back({0,glm::mat4(1),"eyesight_background"});
    model.boundsMin = {-10000,-10000,-5000}; model.boundsMax = {10000,10000,-5000};
    return model;
}

Pixel pixel(int x = width/2, int y = height/2) {
    Pixel result{};
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(x,y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,result.data());
    return result;
}

float linear(float color) {
    color /= 255.f;
    return color <= .04045f ? color / 12.92f : std::pow((color + .055f) / 1.055f, 2.4f);
}

float srgb(float color) {
    color = std::max(color, 0.f);
    return std::clamp(color <= .0031308f ? color * 12.92f :
        1.055f * std::pow(color, 1.f / 2.4f) - .055f, 0.f, 1.f) * 255.f;
}

void requireColor(Pixel actual, Pixel opaque, Pixel background, float saturation, float opacity) {
    const std::array<float,3> color{linear(opaque[0]),linear(opaque[1]),linear(opaque[2])};
    const float gray = .2126f*color[0] + .7152f*color[1] + .0722f*color[2];
    for (std::size_t channel = 0; channel < 3; ++channel) {
        const float adjusted = srgb(gray + saturation * (color[channel] - gray));
        const float expected = opacity * adjusted + (1.f - opacity) * background[channel];
        require(std::abs(float(actual[channel]) - expected) <= 2.f,
            "Actor saturation/fade must match the player's eyesight");
    }
    require(actual[3] == background[3], "Eyesight must preserve opaque scene alpha");
}

float rawDepth(const viewer::Camera& camera, viewer::SceneDepthMode mode, float metres) {
    const bool reversed = mode == viewer::SceneDepthMode::Reversed32;
    const auto clip = camera.projection(float(width)/height,reversed) * glm::vec4(0,0,-metres,1);
    return reversed ? clip.z/clip.w : clip.z/clip.w*.5f+.5f;
}

struct Fixture {
    bool canine;
    float rootDistance;
    viewer::ZombieLayer zombies;
    viewer::DogLayer dogs;
    viewer::Camera camera;
    std::unique_ptr<viewer::Renderer> renderer;

    Fixture(bool dog, float distance, viewer::SceneDepthMode mode, float offsetZ = 0,
            glm::vec4 color = {.35f,.30f,.25f,1}, glm::vec3 litNormal = {})
        : canine(dog), rootDistance(distance) {
        const auto transform = glm::translate(glm::mat4(1),{0,0,-distance});
        auto asset = actorAsset(offsetZ,color);
        if (litNormal != glm::vec3(0)) {
            asset.model.materials.front().unlit = false;
            for (auto& vertex : asset.animation.front().frames)
                vertex.normal = glm::vec4(litNormal, 0);
        }
        if (canine) {
            dogs.assetBounds.push_back({asset.model.boundsMin,asset.model.boundsMax});
            dogs.assets.push_back(std::move(asset)); dogs.lodAssets.emplace_back();
            viewer::DogInstance instance; instance.root = instance.transform = transform;
            dogs.instances.push_back(instance);
        } else {
            zombies.assets.push_back(std::move(asset));
            viewer::ZombieInstance instance;
            instance.transform = instance.restTransform = instance.restRoot = transform;
            zombies.instances.push_back(instance); zombies.rebuildSpatialIndex();
        }
        renderer = std::make_unique<viewer::Renderer>(backgroundModel(),VIEWER_SHADER_DIR,nullptr,
            canine ? nullptr : &zombies,nullptr,canine ? &dogs : nullptr);
        renderer->setSceneDepthMode(mode); renderer->resize(width,height);
        renderer->setShadows(false); renderer->setHaze(false); renderer->setGroundFog(false);
        renderer->setZombieDistanceDetail(false);
        camera.setPosition({0,0,0}); camera.setOrientation(-90,0);
    }

    std::size_t visible() const { return canine ? renderer->dogVisibleCount() : renderer->zombieVisibleCount(); }

    Pixel opaqueReference() {
        // Bare dogs retain their finite raw-rendering cutoff. Move the observer
        // for a source-color reference; this unlit color is distance-independent.
        camera.setPosition({0,0,-std::max(rootDistance - 100.f, 0.f)});
        renderer->render(camera,.5);
        require(visible() == 1, "Synthetic actor must render for its source-color reference");
        const auto result = pixel();
        camera.setPosition({0,0,0});
        return result;
    }
};

void checkRimLight(bool canine) {
    // Same silhouette, albedo and distance. Only the incident angle changes.
    const auto sample = [&](glm::vec3 normal) {
        Fixture fixture(canine, 10, viewer::SceneDepthMode::Conventional24, 0, {.02f,.02f,.02f,1}, normal);
        fixture.renderer->setSky(true);
        fixture.renderer->setFlashlight(false);
        viewer::SunLighting ambient;
        ambient.color = glm::vec3(0);
        fixture.renderer->setLighting(ambient);
        fixture.renderer->setPlayerAttributes(viewer::PlayerAttributes{});
        fixture.renderer->render(fixture.camera,.5);
        require(fixture.visible() == 1, "Missing rim light fixture");
        return pixel();
    };
    const auto face = sample({0,0,1});
    const auto edge = sample({1,0,0});
    require(edge[2] > face[2]+12 && edge[2] > edge[0]+8 && edge[3] == face[3],
            "Grazing actor surfaces must pick up cool light without changing opacity");
}

void checkRangeAndColor(bool canine, viewer::SceneDepthMode mode, float eyesight, float distance) {
    Fixture fixture(canine,distance,mode);
    const auto opaque = fixture.opaqueReference();
    const auto background = pixel(0,0);
    viewer::PlayerAttributes attributes; attributes.setEyesight(eyesight);
    fixture.renderer->setPlayerAttributes(attributes);
    fixture.renderer->render(fixture.camera,.5);
    const auto settings = viewer::eyesightRenderSettings(attributes,
        fixture.camera.projection(float(width)/height)[1][1]);
    const float opacity = settings.opacity(distance);
    if (opacity == 0) {
        require(fixture.visible() == 0 && pixel() == background,
            "An actor at/after the sight endpoint must be completely invisible");
        float depth = 0;
        glReadPixels(width/2,height/2,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&depth);
        require(std::abs(depth-rawDepth(fixture.camera,mode,5000)) < 1e-6f,
            "Invisible actors must not write foreground depth");
    } else {
        require(fixture.visible() == 1, "A root inside the sight endpoint must remain visible");
        const float saturation = !canine && eyesight > 1.f
            ? (distance < 50.f ? 1.f + distance / 50.f :
               2.f + 2.f * std::clamp((distance - 50.f) / 150.f, 0.f, 1.f)) : eyesight;
        requireColor(pixel(),opaque,background,saturation,opacity);
        if (!canine) require(fixture.renderer->zombieDrawCalls() == 1,
            "Eyesight must retain existing zombie draw batches");
        float depth = 0;
        glReadPixels(width/2,height/2,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&depth);
        require(std::abs(depth-rawDepth(fixture.camera,mode,distance)) < 1e-6f,
            "Partially visible actors must keep depth writes enabled");
    }
    GLboolean writes = GL_FALSE;
    glGetBooleanv(GL_DEPTH_WRITEMASK,&writes);
    require(writes && !glIsEnabled(GL_BLEND), "Actor eyesight must restore camera blend state");
    if (!canine) {
        const auto reference = pixel();
        const auto count = fixture.visible();
        fixture.renderer->setEarlyCrowd(true);
        Pixel beforeFade{};
        fixture.renderer->render(fixture.camera,.5,[&] { beforeFade = pixel(); });
        require(pixel() == reference && fixture.visible() == count && fixture.renderer->zombieDrawCalls() == count,
                "Splitting actor passes changed the final color or counted an actor twice");
        if (distance + .02f < settings.opaqueDistance)
            require(beforeFade == reference, "Nearby opaque actor missed the early pass");
        if (opacity < 1.f)
            require(beforeFade == background, "A faded actor was drawn before its background");
    }
}

void checkScopeAndRoot(bool canine, viewer::SceneDepthMode mode) {
    Fixture scoped(canine,300,mode);
    const auto opaque = scoped.opaqueReference();
    const auto background = pixel(0,0);
    viewer::PlayerAttributes attributes; attributes.setEyesight(.5f);
    scoped.renderer->setPlayerAttributes(attributes);
    scoped.renderer->render(scoped.camera,.5);
    require(scoped.visible() == 0, "An unscoped actor beyond eyesight must be omitted");
    scoped.camera.cycleViewMode();
    scoped.renderer->render(scoped.camera,.5);
    const auto settings = viewer::eyesightRenderSettings(attributes,
        scoped.camera.projection(float(width)/height)[1][1]);
    require(scoped.visible() == 1, "Scope magnification must extend zombie and dog visibility");
    requireColor(pixel(),opaque,background,.5f,settings.opacity(300));

    // Geometry extends beyond the opaque threshold, but the actor's root is
    // the shared opacity reference. Bounds-center culling must not cut it early.
    Fixture rootOpaque(canine,100,mode,-40);
    const auto wholeOpaque = rootOpaque.opaqueReference();
    attributes.setEyesight(1);
    rootOpaque.renderer->setPlayerAttributes(attributes);
    rootOpaque.renderer->render(rootOpaque.camera,.5);
    require(rootOpaque.visible() == 1 && pixel() == wholeOpaque,
        "Opacity must follow the actor root rather than each surface's distance");

    Fixture boundary(canine,199,mode,-40);
    boundary.renderer->setPlayerAttributes(attributes);
    boundary.renderer->render(boundary.camera,.5);
    require(boundary.visible() == 1,
        "Conservative query bounds must retain a visible root with farther geometry");
}

void checkMixedCrowd(viewer::SceneDepthMode mode) {
    viewer::ZombieLayer zombies;
    zombies.assets.push_back(actorAsset(0,{.8f,.2f,.1f,1}));
    for (const auto offset : {glm::vec3(-8,0,-20), glm::vec3(48,0,-150)}) {
        auto& instance = zombies.instances.emplace_back();
        instance.transform = instance.restTransform = instance.restRoot = glm::translate(glm::mat4(1),offset);
    }
    zombies.rebuildSpatialIndex();
    viewer::Renderer renderer(backgroundModel(),VIEWER_SHADER_DIR,nullptr,&zombies);
    renderer.setSceneDepthMode(mode);
    renderer.resize(width,height);
    renderer.setShadows(false);
    renderer.setZombieDistanceDetail(false);
    renderer.setPlayerAttributes(viewer::PlayerAttributes{});
    viewer::Camera camera;
    camera.setPosition({0,0,0}); camera.setOrientation(-90,0);
    const auto capture = [&](double seconds = .5) {
        renderer.render(camera,.5,{},seconds);
        std::vector<Pixel> image(width*height);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,image.data());
        return image;
    };
    const auto reference = capture();
    const auto triangles = renderer.zombieRenderStats().cameraTriangles;
    require(renderer.zombieVisibleCount()==2 && renderer.zombieDrawCalls()==1,
            "Expected one mixed-opacity instance batch");
    renderer.setEarlyCrowd(true);
    require(capture()==reference && renderer.zombieVisibleCount()==2 && renderer.zombieDrawCalls()==2 &&
            renderer.zombieRenderStats().cameraTriangles==triangles, "Split crowd lost or duplicated geometry");
    renderer.setEarlyCrowd(false);
    require(capture()==reference && renderer.zombieDrawCalls()==1, "Early instance list survived disabling the trial");
    renderer.setDistantSceneCache(true);
    const auto cached = capture();
    require(renderer.distantCacheStats().refreshed, "Expected a cached background behind the actors");
    renderer.setAdaptiveScenery(true);
    renderer.setEarlyCrowd(true);
    require(capture()==cached && renderer.distantCacheStats().refreshed,
            "Early crowd changed the mixed-opacity scene on a cache refresh");
    require(capture(.6)==cached && !renderer.distantCacheStats().refreshed && renderer.zombieDrawCalls()==2,
            "Adaptive reuse changed the foreground crowd or skipped an actor pass");
    renderer.setCrowdShading(viewer::CrowdShading::TriangleIds);
    require(capture(.7)==cached && renderer.sceneStats().specializedCrowdTriangles==2,
            "Visibility buffer changed a mixed crowd or captured the fading actor");
    renderer.setCrowdShading(viewer::CrowdShading::OpaqueForward);
    require(capture(.75)==cached && renderer.sceneStats().specializedCrowdTriangles==2,
            "Opaque forward shader changed the mixed crowd or captured the fading actor");
    renderer.setMuzzleFlash({{-8,0,-18},{4,2,1},8});
    const auto lit = capture(.75);
    require(lit!=cached && renderer.sceneStats().specializedCrowdTriangles==2,
            "Muzzle flash skipped lighting or switched the opaque crowd to the general shader");
    renderer.setCrowdShading(viewer::CrowdShading::Standard);
    require(capture(.75)==lit, "Opaque crowd muzzle lighting differs from the general shader");
    renderer.setCrowdShading(viewer::CrowdShading::TriangleIds);
    require(capture(.75)==lit && renderer.sceneStats().specializedCrowdTriangles==2,
            "Visibility resolve lost the muzzle light or fell back to the general shader");
    renderer.setCrowdShading(viewer::CrowdShading::OpaqueForward);
    renderer.setMuzzleFlash({});
    require(capture(.75)==cached, "Expired muzzle flash still lit the crowd");
    const auto setStain = [&](unsigned value) {
        zombies.instances[0].bodyStains = value;
        zombies.markRenderChanged(0, false);
        renderer.updateZombies(zombies);
    };
    setStain(15);
    const auto stained = capture(.76);
    require(renderer.sceneStats().specializedCrowdTriangles==0, "Opaque shader ignored a body stain");
    renderer.setCrowdShading(viewer::CrowdShading::Standard);
    require(capture(.77)==stained, "Stained actor fallback changed the image");
    setStain(0);
    renderer.setCrowdShading(viewer::CrowdShading::OpaqueForward);
    require(capture(.78)==cached && renderer.sceneStats().specializedCrowdTriangles==2,
            "Opaque shading did not resume after clearing the stain");
    renderer.setEarlyCrowd(false);
    require(capture(.8)==cached && renderer.sceneStats().specializedCrowdTriangles==0,
            "Disabling the early pass kept stale visibility IDs");
}

void checkCrowdShaderBatches(viewer::SceneDepthMode mode) {
    viewer::ZombieLayer zombies;
    zombies.assets.push_back(actorAsset(0,{.8f,.3f,.1f,1}));
    zombies.assets.push_back(actorAsset(0,{.1f,.8f,.2f,1}));
    zombies.assets.push_back(actorAsset(0,{.1f,.2f,.8f,1}));
    zombies.assets.back().model.materials.front().alphaMode = "MASK";
    // A second mesh overlaps the next actor's first mesh at equal depth.
    // Grouping by shader outside the mesh loop would reorder this overlap.
    auto& asset = zombies.assets.front();
    auto second = actorAsset(0,{.7f,.1f,.8f,1});
    const glm::vec3 shift(9,5,0);
    for (auto& vertex : second.model.primitives.front().vertices) vertex.position += shift;
    for (auto& vertex : second.animation.front().frames) vertex.position += glm::vec4(shift,0);
    second.model.primitives.front().material = 1;
    asset.model.materials.push_back(second.model.materials.front());
    asset.model.primitives.push_back(std::move(second.model.primitives.front()));
    asset.animation.push_back(std::move(second.animation.front()));
    asset.model.boundsMax += shift;
    const auto add = [&](unsigned assetId, float x, float y) {
        auto& instance = zombies.instances.emplace_back();
        instance.asset = assetId;
        instance.transform = instance.restTransform = instance.restRoot =
            glm::translate(glm::mat4(1),glm::vec3(x,y,-28));
    };
    // Actors 1 and 2 coincide. Drawing all clean instances first would
    // change the winning color when only the first of those two is stained.
    for (float x : {-14.f,0.f,0.f,6.f,10.f,14.f}) add(0,x,0);
    add(1,-6,-9);
    add(2,6,-9);
    zombies.rebuildSpatialIndex();
    viewer::Renderer renderer(backgroundModel(),VIEWER_SHADER_DIR,nullptr,&zombies);
    renderer.setSceneDepthMode(mode);
    renderer.resize(width,height);
    renderer.setShadows(false);
    renderer.setZombieDistanceDetail(false);
    renderer.setPlayerAttributes(viewer::PlayerAttributes{});
    renderer.setEarlyCrowd(true);
    viewer::Camera camera;
    camera.setPosition({0,0,0}); camera.setOrientation(-90,0);
    const auto capture = [&](viewer::CrowdShading shading) {
        renderer.setCrowdShading(shading);
        renderer.render(camera,.5);
        std::vector<Pixel> color(width*height);
        std::vector<float> depth(width*height);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,color.data());
        glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
        require(glGetError()==GL_NO_ERROR && renderer.zombieVisibleCount()==8 &&
                renderer.zombieRenderStats().cameraTriangles==28,"Mixed crowd lost or duplicated actors");
        return std::make_pair(std::move(color),std::move(depth));
    };
    const auto check = [&](unsigned stains, std::size_t fastTriangles, std::size_t calls) {
        for (unsigned i=0; i<6; ++i) {
            zombies.instances[i].bodyStains = (stains & (1u<<i)) ? 0xffffff : 0;
            zombies.markRenderChanged(i,false);
        }
        renderer.updateZombies(zombies);
        const auto reference = capture(viewer::CrowdShading::Standard);
        require(capture(viewer::CrowdShading::OpaqueForward)==reference,
                "Shader batching changed color or depth on overlapping actors");
        require(renderer.sceneStats().specializedCrowdTriangles==fastTriangles &&
                renderer.zombieDrawCalls()==calls,"Wrong specialization or draw count for a mixed crowd");
        return pixel();
    };
    const auto stained = check(0b000010,22,8);
    require(check(0b000100,22,8)!=stained,"Coincident instances must expose draw order");
    check(0b001010,18,12);
    check(0b101010,2,4); // More than five runs only disables this asset.
    const auto ids = capture(viewer::CrowdShading::TriangleIds);
    require(!renderer.sceneStats().specializedCrowdTriangles && capture(viewer::CrowdShading::Standard)==ids,
            "Triangle capture must retain its whole-list fallback");
    check(0,26,4);
    renderer.setNight(true);
    check(0b000010,0,4);
}

void checkCrowdDepth(viewer::SceneDepthMode mode) {
    viewer::ZombieLayer zombies;
    zombies.assets.push_back(actorAsset(0,{.8f,.2f,.1f,1}));
    zombies.assets.push_back(actorAsset(0,{.1f,.8f,.2f,1}));
    zombies.assets.push_back(actorAsset(0,{.1f,.2f,.8f,0}));
    zombies.assets.back().model.materials.front().alphaMode = "MASK";
    const auto add = [&](unsigned asset, float x, float z) {
        auto& actor = zombies.instances.emplace_back();
        actor.asset = asset;
        actor.transform = actor.restTransform = actor.restRoot =
            glm::scale(glm::translate(glm::mat4(1),{x,0,z}),glm::vec3(.05f));
    };
    add(0,0,-6); // Same mesh as the next two, excluded from the depth subset.
    add(0,0,-1.25f);
    add(0,.5f,-1.45f);
    add(1,0,-1.25f); // Exact depth tie across two materials.
    add(2,0,-1); // Transparent cutout in front of both.
    zombies.rebuildSpatialIndex();
    const auto model = backgroundModel();
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR,nullptr,&zombies);
    renderer.setSceneDepthMode(mode);
    renderer.resize(width,height);
    renderer.setShadows(false);
    renderer.setPlayerAttributes(viewer::PlayerAttributes{});
    renderer.setEarlyCrowd(true);
    viewer::Camera camera;
    camera.setPosition({0,0,0});
    camera.setOrientation(-90,0);
    const auto capture = [&](viewer::CrowdShading shading) {
        renderer.setCrowdShading(shading);
        renderer.render(camera,.5);
        std::vector<Pixel> color(width*height);
        std::vector<float> depth(width*height);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,color.data());
        glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
        require(renderer.zombieVisibleCount()==5, "Crowd depth duplicated visible actors");
        return std::make_pair(std::move(color),std::move(depth));
    };
    const auto compare = [&](std::size_t extra) {
        const auto reference = capture(viewer::CrowdShading::Standard);
        require(capture(viewer::CrowdShading::OpaqueForward)==reference,
                "Crowd depth changed an overlapping actor's color or depth");
        const auto& stats = renderer.zombieRenderStats();
        require(stats.depthTriangles==extra && stats.cameraTriangles==10+extra,
                "Crowd depth selected the wrong instances");
    };
    compare(6);
    require(pixel()[0]>pixel()[1] && renderer.zombieDrawCalls()==5, "First actor lost the depth tie");
    const auto before = capture(viewer::CrowdShading::OpaqueForward);
    renderer.warmMaterials(camera.aimed({0,0,1}), model);
    require(capture(viewer::CrowdShading::OpaqueForward)==before &&
            renderer.zombieRenderStats().depthTriangles==6 && renderer.zombieDrawCalls()==5,
            "Hidden crowd draws changed the first visible poses, depth or draw list");
    camera.setPosition({0,0,.7f});
    compare(0);
    camera.setPosition({0,0,0});
    compare(6);
    zombies.instances[3].bodyStains = 15;
    zombies.markRenderChanged(3,false);
    renderer.updateZombies(zombies);
    compare(0);
    viewer::Renderer::checkErrors("nearby crowd depth");
}

void checkVisibilityBuffer(viewer::SceneDepthMode mode) {
    viewer::ZombieLayer zombies;
    zombies.assets.push_back(actorAsset(0,{.8f,.2f,.1f,1}));
    zombies.assets.push_back(actorAsset(0,{.1f,.8f,.2f,1}));
    auto& asset = zombies.assets.front();
    asset.model.materials.front().unlit = false;
    asset.model.materials.front().baseColorTexture = 0;
    asset.model.textures.push_back({0,GL_LINEAR,GL_LINEAR});
    asset.model.images.push_back({2,2,{255,128,64,255, 64,128,255,255, 64,255,128,255, 128,64,255,255}});
    auto& vertices = asset.model.primitives.front().vertices;
    vertices[0].color = {.2f,.4f,.9f,1};
    vertices[0].uv = {.25f,.25f}; vertices[1].uv = {.75f,.25f};
    vertices[2].uv = {.75f,.75f}; vertices[3].uv = {.25f,.75f};
    // Both instances use the same local primitive IDs. Different distances,
    // orientation and per-corner values expose stale offsets or wrong weights.
    for (const auto offset : {glm::vec3(-7,0,-24), glm::vec3(7,0,-22), glm::vec3(0,0,-18)}) {
        auto& instance = zombies.instances.emplace_back();
        instance.asset = offset.x == 0 ? 1 : 0;
        auto transform = glm::translate(glm::mat4(1),offset);
        if (offset.x != 0) transform = glm::rotate(transform,offset.x < 0 ? .31f : 2.9f,glm::vec3(0,1,0));
        instance.transform = instance.restTransform = instance.restRoot = transform;
    }
    zombies.rebuildSpatialIndex();
    viewer::Renderer renderer(backgroundModel(),VIEWER_SHADER_DIR,nullptr,&zombies);
    renderer.setSceneDepthMode(mode);
    renderer.setEarlyCrowd(true);
    renderer.setZombieDistanceDetail(false);
    renderer.setShadows(false);
    viewer::PlayerAttributes attributes;
    attributes.setEyesight(1.5f);
    renderer.setPlayerAttributes(attributes);
    viewer::Camera camera;
    camera.setPosition({.5f,.5f,0}); camera.setOrientation(-88,-1);
    renderer.setCrowdShading(viewer::CrowdShading::TriangleIds);
    for (int w : {width,width/2}) {
        renderer.resize(w,height);
        const auto capture = [&] {
            renderer.render(camera,.5);
            std::vector<Pixel> color(w*height);
            std::vector<float> depth(w*height);
            glReadPixels(0,0,w,height,GL_RGBA,GL_UNSIGNED_BYTE,color.data());
            glReadPixels(0,0,w,height,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
            require(glGetError()==GL_NO_ERROR,"GL error in visibility buffer capture");
            return std::make_pair(std::move(color),std::move(depth));
        };
        renderer.setEarlyCrowd(false);
        const auto reference = capture();
        require(renderer.sceneStats().specializedCrowdTriangles==0,"Visibility ran without the early crowd");
        renderer.setEarlyCrowd(true);
        const auto actual = capture();
        require(renderer.sceneStats().specializedCrowdTriangles==6,"Missing visibility triangle records");
        require(reference.second==actual.second,"Visibility pass changed camera depth");
        for (std::size_t i=0; i<reference.first.size(); ++i)
            for (int c=0; c<4; ++c)
                require(std::abs(reference.first[i][c]-actual.first[i][c])<=1,
                        "Visibility pass reconstructed the wrong surface");
    }
    renderer.setNight(true);
    renderer.render(camera,.5);
    require(renderer.sceneStats().specializedCrowdTriangles==0,"Night lighting needs the forward path");
    renderer.setNight(false);
    renderer.setCrowdShading(viewer::CrowdShading::Standard);
    renderer.render(camera,.5);
    require(renderer.sceneStats().specializedCrowdTriangles==0,"Disabled visibility pass ran");

    // A second, different palette cannot use the shared texture lookup.
    auto& other = zombies.assets.back().model;
    other.textures = asset.model.textures;
    other.images = asset.model.images;
    other.images.front().rgba.front() = 0;
    other.materials.front().baseColorTexture = 0;
    viewer::Renderer incompatible(backgroundModel(),VIEWER_SHADER_DIR,nullptr,&zombies);
    incompatible.resize(width,height);
    incompatible.setPlayerAttributes(attributes);
    incompatible.setEarlyCrowd(true);
    incompatible.setCrowdShading(viewer::CrowdShading::TriangleIds);
    incompatible.render(camera,.5);
    require(incompatible.sceneStats().specializedCrowdTriangles==0 && incompatible.zombieVisibleCount()==3,
            "Incompatible palettes must retain the whole forward crowd");
    std::vector<Pixel> forward(width*height), direct(width*height);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,forward.data());
    incompatible.setCrowdShading(viewer::CrowdShading::OpaqueForward);
    incompatible.render(camera,.5);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,direct.data());
    require(direct==forward && incompatible.sceneStats().specializedCrowdTriangles==6,
            "Opaque forward shader failed to preserve separate textures and actor eyesight");
}

viewer::Model actorGroundScene() {
    viewer::Model model;
    model.materials.resize(2);
    model.materials[0].baseColor = {.07f,.4f,.12f,1};
    model.materials[1].baseColor = {.6f,.49f,.31f,1};
    interior_fixture::quad(model,{-200,0,-200},{-200,0,200},{200,0,200},{200,0,-200},"terrain");
    interior_fixture::quad(model,{-10,0,-13},{10,0,-13},{10,5,-13},{-10,5,-13},"building_test_walls");
    model.primitives.back().material = 1;
    interior_fixture::bounds(model);
    return model;
}

void checkEarlyActorTerrain(viewer::SceneDepthMode mode) {
    auto model = actorGroundScene();
    viewer::ZombieLayer zombies;
    zombies.assets.push_back(actorAsset(0,{.8f,.2f,.1f,1}));
    auto& actor = zombies.instances.emplace_back();
    actor.transform = actor.restTransform = actor.restRoot =
        glm::scale(glm::translate(glm::mat4(1),{0,1,-8}),glm::vec3(.25f));
    zombies.rebuildSpatialIndex();
    // Keep a dense set of cards at the actor's side as it approaches the camera.
    viewer::TreeLayer trees;
    trees.assets.push_back({"near",{},billboard_test::asset()});
    trees.instances.assign(24,billboard_test::instance(trees.assets.front().model,
        glm::scale(glm::translate(glm::mat4(1),{.5f,0,-7.8f}),glm::vec3(.2f,.35f,.2f))));
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR,&trees,&zombies);
    renderer.resize(width,height);
    renderer.setSceneDepthMode(mode);
    renderer.setShadows(false);
    renderer.setDistantSceneCache(true);
    renderer.setEarlyCrowd(true);
    renderer.setPlayerAttributes(viewer::PlayerAttributes{});
    viewer::Camera camera;
    camera.setPosition({0,2.2f,0});
    camera.setOrientation(-90,-12);
    const auto renderDepth = [&] {
        renderer.render(camera,.5);
        std::vector<float> depth(width*height);
        glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
        return depth;
    };
    renderer.setDeferredTerrain(false);
    const auto reference = renderDepth();
    const auto actorColor = pixel();
    require(renderer.zombieVisibleCount()==1 && actorColor[0]>actorColor[1] &&
            !renderer.sceneStats().terrainQueryIssued, "Expected the actor in front of full-resolution ground");
    renderer.setDeferredTerrain(std::nullopt);
    for (int i=0; i<10 && !renderer.sceneStats().halfResolutionTerrain; ++i) {
        require(renderDepth()==reference && pixel()==actorColor && !renderer.sceneStats().deferredTerrain &&
                !renderer.sceneStats().earlyTreeDepth,
                "Adaptive terrain changed early actor colour, depth or draw order");
    }
    require(renderer.sceneStats().halfResolutionTerrain, "A small early actor disabled adaptive terrain");
    camera.setPosition({0,1,-7});
    renderer.setBeforeTerrain({});
    const auto nearDepth = renderDepth();
    std::vector<Pixel> original(width*height), actual(width*height);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,original.data());
    renderer.setBeforeTerrain(viewer::treesBeforeShading);
    require(renderDepth()==nearDepth && renderer.sceneStats().earlyTreeDepth,
            "Nearby foliage must reject hidden terrain without changing actor depth");
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,actual.data());
    require(actual==original, "Moving the leaf masks changed the foreground actor or terrain");
    require(!renderer.sceneStats().halfResolutionTerrain && !renderer.sceneStats().terrainQueryIssued &&
            !renderer.sceneStats().deferredTerrain, "Foreground actor should keep the direct terrain draw");
    camera.setPosition({0,2.2f,0});
    require(renderDepth()==reference && renderer.sceneStats().terrainCoverage < 0,
            "Ground coverage survived a gap in adaptive shading");
    viewer::Renderer::checkErrors("early actors and adaptive terrain");
}

void checkSurfaceBuffer(viewer::SceneDepthMode mode) {
    auto model = actorGroundScene();
    viewer::VehicleLayer cars(std::make_shared<viewer::PhysicsWorld>());
    cars.add({-1,.8f,-6});
    viewer::ZombieLayer zombies;
    zombies.assets.push_back(actorAsset(0,{.8f,.2f,.1f,1}));
    for (float z : {-8.f,-16.f,-150.f}) {
        auto& actor = zombies.instances.emplace_back();
        actor.transform = actor.restTransform = actor.restRoot =
            glm::scale(glm::translate(glm::mat4(1),{1,1,z}),glm::vec3(.25f));
    }
    zombies.rebuildSpatialIndex();
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR,nullptr,&zombies);
    renderer.setSceneDepthMode(mode);
    renderer.setTerrainGrass(false);
    renderer.setShadows(false);
    renderer.setEarlyCrowd(true);
    renderer.setPlayerAttributes(viewer::PlayerAttributes{});
    renderer.updateVehicles(cars);
    viewer::Camera camera;
    camera.setPosition({0,2.2f,0}); camera.setOrientation(-90,-8);
    for (bool ao : {false,true}) {
        renderer.setAmbientOcclusion(ao);
        const int w = ao ? width/2 : width;
        renderer.resize(w,height);
        const auto capture = [&] {
            renderer.render(camera,.5);
            std::vector<Pixel> color(w*height);
            std::vector<float> depth(w*height);
            glReadPixels(0,0,w,height,GL_RGBA,GL_UNSIGNED_BYTE,color.data());
            glReadPixels(0,0,w,height,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
            viewer::Renderer::checkErrors("compact surface pass");
            return std::make_pair(std::move(color),std::move(depth));
        };
        renderer.setSurfaceBuffer(false);
        const auto reference = capture();
        renderer.setSurfaceBuffer(true);
        const auto actual = capture();
        const auto& groups = renderer.sceneStats().surfaces;
        require(groups.active && groups.terrainDraws && groups.buildingDraws && groups.vehicleDraws &&
                groups.actorTriangles==4 && renderer.zombieVisibleCount()==3,
                "Expected four surface groups with the fading actor left in the forward draw");
        require(actual.second==reference.second,"The compact buffer changed camera depth");
        for (std::size_t i=0; i<actual.first.size(); ++i)
            for (std::size_t c=0; c<4; ++c)
                require(std::abs(actual.first[i][c]-reference.first[i][c])<=3,
                        "The compact buffer lost surface color or occlusion");
    }
    renderer.renderBlack();
    require(!renderer.sceneStats().surfaces.active,"A black frame retained the preceding surface counts");
    renderer.setAmbientOcclusion(false);
    renderer.setNight(true);
    renderer.render(camera,.5);
    require(!renderer.sceneStats().surfaces.active,"Night should retain the regular lighting path");
    renderer.setNight(false);
    renderer.render(camera,.5);
    require(renderer.sceneStats().surfaces.active,"Daylight failed to restore the surface buffer");
    viewer::Renderer::checkErrors("surface pass after depth attachment changes");
}

void checkOpaqueOcclusion(bool canine, viewer::SceneDepthMode mode) {
    Fixture fixture(canine,150,mode);
    const auto opaque = fixture.opaqueReference();
    viewer::PlayerAttributes attributes;
    fixture.renderer->setPlayerAttributes(attributes);
    Pixel background{};
    const auto plane = [&](float metres) {
        const GLfloat color[]{.15f,.65f,.3f,1};
        const auto depth = rawDepth(fixture.camera,mode,metres);
        glClearBufferfv(GL_COLOR,0,color); glClearBufferfv(GL_DEPTH,0,&depth);
        background = pixel();
    };
    fixture.renderer->render(fixture.camera,.5,[&] { plane(1000); });
    requireColor(pixel(),opaque,background,1,.5f);
    fixture.renderer->render(fixture.camera,.5,[&] { plane(5); });
    require(pixel() == background, "Nearer opaque geometry must hide eyesight-affected actors");
    fixture.renderer->clearPlayerAttributes();
    fixture.renderer->render(fixture.camera,.5);
    require(pixel() == opaque, "Clearing attributes must restore raw actor rendering");
}

void checkHighSaturationScope(bool canine, viewer::SceneDepthMode mode) {
    // The normal view hides actors at 200 m. A scope exposes the saturation
    // endpoint and cap while keeping the same physical-distance color rule.
    for (const float distance : {200.f,300.f}) {
        Fixture fixture(canine,distance,mode);
        const auto opaque = fixture.opaqueReference();
        const auto background = pixel(0,0);
        viewer::PlayerAttributes attributes; attributes.setEyesight(1.5f);
        fixture.camera.cycleViewMode();
        fixture.renderer->setPlayerAttributes(attributes);
        fixture.renderer->render(fixture.camera,.5);
        require(fixture.visible() == 1, "Scoped actors must remain visible beyond 200 m");
        requireColor(pixel(),opaque,background,canine ? 1.5f : 4.f,1.f);
    }
}

void checkFogStrength(bool canine, viewer::SceneDepthMode mode) {
    // Neutral actor/fog colors isolate fog from the existing saturation rules.
    // Each enabled layer contributes log(2) optical depth at the actor's root.
    constexpr float distance = 20.f, fogColor = .8f;
    for (const auto& layers : {std::pair<bool,bool>{true,false}, {false,true}, {true,true}}) {
        Fixture fixture(canine,distance,mode,0,{.3f,.3f,.3f,1});
        const auto clearActor = fixture.opaqueReference();
        viewer::DayNightLighting lighting;
        lighting.fogColor = glm::vec3(fogColor);
        fixture.renderer->setDayNightLighting(lighting);
        viewer::Atmosphere atmosphere;
        atmosphere.startDistance = 0;
        atmosphere.density = std::log(2.f) / distance;
        atmosphere.groundFog.baseHeight = 10;
        atmosphere.groundFog.density = atmosphere.density;
        atmosphere.groundFog.startDistance = 0;
        fixture.renderer->setAtmosphere(atmosphere);
        fixture.renderer->setHaze(layers.first);
        fixture.renderer->setGroundFog(layers.second);
        fixture.renderer->render(fixture.camera,.5);
        const auto world = pixel(0,0);
        const auto fullFogActor = pixel();
        const float fullFog = layers.first && layers.second ? .75f : .5f;

        const auto check = [&](float scale) {
            const auto actual = pixel();
            for (std::size_t channel = 0; channel < 3; ++channel) {
                const float clear = linear(clearActor[channel]);
                const float expected = srgb(clear + (fogColor-clear) * fullFog * scale);
                require(std::abs(float(actual[channel])-expected) <= 2.f,
                    "Actor fog contribution must scale linearly with player eyesight");
            }
        };
        check(1);
        for (const auto& setting : {std::pair<float,float>{.25f,1}, {.5f,1}, {1,1}, {1.5f,.75f}, {2,.5f}}) {
            viewer::PlayerAttributes attributes; attributes.setEyesight(setting.first);
            fixture.renderer->setPlayerAttributes(attributes);
            fixture.renderer->render(fixture.camera,.5);
            check(setting.second);
            require(pixel(0,0) == world, "Player eyesight must not change fog on scenery");
            if (setting.first <= 1) {
                const auto actual = pixel();
                for (std::size_t channel = 0; channel < 3; ++channel)
                    require(std::abs(int(actual[channel])-int(fullFogActor[channel])) <= 1,
                        "Eyesight at or below one must preserve the existing fog contribution");
            }
        }
        fixture.camera.cycleViewMode();
        fixture.renderer->render(fixture.camera,.5);
        check(.5f);
    }
}
} // namespace

int main() {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width,height,"Actor eyesight regression",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); viewer::initializeOpenGL();
    int result = 0;
    try {
        const bool reversedSupported = viewer::sceneClipControl() != nullptr;
        checkRimLight(false);
        checkRimLight(true);
        for (const auto mode : {viewer::SceneDepthMode::Conventional24,viewer::SceneDepthMode::Reversed32}) {
            if (mode == viewer::SceneDepthMode::Reversed32 && !reversedSupported) continue;
            checkMixedCrowd(mode);
            checkCrowdShaderBatches(mode);
            checkCrowdDepth(mode);
            checkVisibilityBuffer(mode);
            checkEarlyActorTerrain(mode);
            checkSurfaceBuffer(mode);
            for (const bool canine : {false,true}) {
                for (const auto& setting : {std::pair<float,float>{1,100}, {1,150}, {1,200},
                                           {.5f,50}, {.5f,75}, {.25f,20}, {.25f,50},
                                           {2,5}, {2,20}, {2,25}, {2,49.9f}, {2,50},
                                           {2,75}, {2,125}, {1.5f,100}, {2,195}, {2,200}})
                    checkRangeAndColor(canine,mode,setting.first,setting.second);
                checkScopeAndRoot(canine,mode);
                checkOpaqueOcclusion(canine,mode);
                checkHighSaturationScope(canine,mode);
                checkFogStrength(canine,mode);
            }
        }
        checkCrowdDepth(viewer::SceneDepthMode::Conventional32);
        viewer::Renderer::checkErrors("Zombie and dog eyesight rendering");
        std::cout << "Zombie/dog eyesight color, opacity, fog, scope, root and depth checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
