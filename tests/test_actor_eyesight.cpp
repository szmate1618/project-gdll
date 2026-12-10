#include "renderer.hpp"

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
            glm::vec4 color = {.35f,.30f,.25f,1})
        : canine(dog), rootDistance(distance) {
        const auto transform = glm::translate(glm::mat4(1),{0,0,-distance});
        auto asset = actorAsset(offsetZ,color);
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
        for (const auto mode : {viewer::SceneDepthMode::Conventional24,viewer::SceneDepthMode::Reversed32}) {
            if (mode == viewer::SceneDepthMode::Reversed32 && !reversedSupported) continue;
            checkMixedCrowd(mode);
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
        viewer::Renderer::checkErrors("Zombie and dog eyesight rendering");
        std::cout << "Zombie/dog eyesight color, opacity, fog, scope, root and depth checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
