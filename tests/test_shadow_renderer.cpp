#include "renderer.hpp"
#include "door_layer.hpp"
#include "physics_world.hpp"
#include "box_layer.hpp"
#include "dog_layer.hpp"
#include "graphics_settings.hpp"
#include "window_mode.hpp"

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
constexpr int width = 640, height = 480;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void requireWindowSize(GLFWwindow* window, int width, int height, const char* message) {
    // A visible window's resize is acknowledged asynchronously by the desktop.
    const auto deadline = glfwGetTime() + 1;
    int actualWidth, actualHeight;
    do {
        glfwGetWindowSize(window, &actualWidth, &actualHeight);
        if (actualWidth == width && actualHeight == height) return;
        glfwWaitEventsTimeout(.01);
    } while (glfwGetTime() < deadline);
    throw std::runtime_error(std::string(message) + ": got " + std::to_string(actualWidth) + "x" + std::to_string(actualHeight));
}

void requireMaximized(GLFWwindow* window) {
    const auto deadline = glfwGetTime() + 1;
    int top = 0;
    do {
        glfwGetWindowFrameSize(window, nullptr, &top, nullptr, nullptr);
        if (glfwGetWindowAttrib(window, GLFW_MAXIMIZED) && top > 0) return;
        glfwWaitEventsTimeout(.01);
    } while (glfwGetTime() < deadline);
    require(glfwGetWindowAttrib(window, GLFW_MAXIMIZED), "Desktop must maximize the application window");
    require(top > 0, "Maximized window must retain its visible title bar");
}

void requireWindowed(GLFWwindow* window, int width, int height) {
    // On X11 the requested dimensions can be transiently correct until the
    // window manager restores the title bar. Check the decorated client area.
    int top = 0;
    const auto deadline = glfwGetTime() + 1;
    do {
        glfwGetWindowFrameSize(window, nullptr, &top, nullptr, nullptr);
        if (top > 0 && !glfwGetWindowAttrib(window, GLFW_MAXIMIZED)) break;
        glfwWaitEventsTimeout(.01);
    } while (glfwGetTime() < deadline);
    require(top > 0 && !glfwGetWindowAttrib(window, GLFW_MAXIMIZED) && !glfwGetWindowMonitor(window) &&
            glfwGetWindowAttrib(window, GLFW_DECORATED), "Windowed mode must restore the title bar and release the monitor");
    requireWindowSize(window, width, height, "Windowed mode must restore the original client area");
}

void requireFullscreen(GLFWwindow* window, const GLFWvidmode& desktop) {
    auto* monitor = glfwGetWindowMonitor(window);
    require(monitor != nullptr, "Fullscreen must be a monitor-attached GLFW window");
    requireWindowSize(window, desktop.width, desktop.height, "Fullscreen must cover the desktop");
    const auto* video = glfwGetVideoMode(monitor);
    require(video && video->width == desktop.width && video->height == desktop.height &&
            video->refreshRate == desktop.refreshRate, "Fullscreen must keep the desktop video mode");
    int left, top, right, bottom;
    glfwGetWindowFrameSize(window, &left, &top, &right, &bottom);
    require(!left && !top && !right && !bottom, "Fullscreen must hide all window decorations");
}

viewer::Primitive quad(const std::array<glm::vec3, 4>& positions, glm::vec3 normal, int material) {
    viewer::Primitive result;
    result.material = material;
    const std::array<glm::vec2, 4> uv{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
    for (std::size_t i = 0; i < positions.size(); ++i) {
        viewer::Vertex vertex;
        vertex.position = positions[i];
        vertex.normal = normal;
        vertex.uv = uv[i];
        result.vertices.push_back(vertex);
    }
    result.indices = {0, 1, 2, 0, 2, 3};
    return result;
}

viewer::Model scene(bool masked, bool unlit = false) {
    viewer::Model model;
    viewer::Material ground;
    ground.unlit = unlit;
    model.materials.push_back(ground);
    viewer::Material wall;
    wall.doubleSided = true;
    if (masked) {
        wall.alphaMode = "MASK";
        wall.baseColorTexture = 0;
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
    model.materials.push_back(wall);
    model.primitives.push_back(quad({{{-10, 0, -10}, {-10, 0, 10}, {10, 0, 10}, {10, 0, -10}}}, {0, 1, 0}, 0));
    // This elevated wall is behind the camera but casts onto the visible floor.
    model.primitives.push_back(quad({{{-2, 2, 3}, {2, 2, 3}, {2, 4, 3}, {-2, 4, 3}}}, {0, 0, 1}, 1));
    model.draws.push_back({0, glm::mat4(1), "ground"});
    model.draws.push_back({1, glm::mat4(1), "wall"});
    return model;
}

viewer::Camera cameraAt(glm::vec3 position) {
    viewer::Camera camera;
    camera.setPosition(position);
    camera.look(0, -400); // Look down at 60 degrees.
    return camera;
}

float brightness(const viewer::Camera& camera, glm::vec3 point) {
    const auto clip = camera.projection(static_cast<float>(width) / height) * camera.view() * glm::vec4(point, 1);
    const auto screen = (glm::vec2(clip) / clip.w * 0.5f + 0.5f) * glm::vec2(width, height);
    const int x = static_cast<int>(screen.x), y = static_cast<int>(screen.y);
    require(x > 1 && y > 1 && x < width - 2 && y < height - 2, "Shadow sample outside viewport");
    std::array<unsigned char, 27> pixels{};
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(x - 1, y - 1, 3, 3, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    float sum = 0;
    for (const auto value : pixels) sum += value;
    return sum / static_cast<float>(pixels.size());
}

viewer::SunLighting lighting() {
    viewer::SunLighting light;
    light.direction = {0, 1, 1};
    return light;
}

void checkMovingSun() {
    viewer::Renderer renderer(scene(false), VIEWER_SHADER_DIR);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setFlashlight(false); // Measure only sunlight across the cycle.
    renderer.resize(width, height);
    const auto camera = cameraAt({0, 6, 6});
    const auto sample = [&](double hour, bool shadows, glm::vec3 point) {
        renderer.setDayNightLighting(viewer::dayNightLighting(hour));
        renderer.setShadows(shadows);
        renderer.render(camera);
        return brightness(camera, point);
    };
    // This wall's shadow crosses the floor from west to east as the sun moves.
    const glm::vec3 west{-3, 0, 2}, east{3, 0, 2}, middle{0, 0, 2};
    require(sample(9, false, west) - sample(9, true, west) > 35,
            "Morning sunlight must cast the wall's shadow to the west");
    require(std::abs(sample(9, false, east) - sample(9, true, east)) < 3,
            "Morning shadow must leave the eastern receiver lit");
    require(sample(15, false, east) - sample(15, true, east) > 35,
            "Afternoon sunlight must move the wall's shadow to the east");
    require(std::abs(sample(15, false, west) - sample(15, true, west)) < 3,
            "Afternoon shadow must leave the western receiver lit");
    require(sample(12, false, middle) - sample(12, true, middle) > 35,
            "Noon must retain the nearby sun shadow pass");
    const auto storm = viewer::WeatherOptions{}.at(115);
    auto overcast = viewer::dayNightLighting(12);
    storm.applyLighting(overcast, 115, false);
    renderer.setWeather(storm);
    renderer.setDayNightLighting(overcast);
    int passes = 0;
    const auto countPass = [&](const glm::mat4&) { ++passes; };
    renderer.setShadows(true);
    renderer.render(camera, 115, {}, {}, countPass);
    require(passes == 0 && std::abs(brightness(camera, middle) - brightness(camera, west)) < 2,
            "Overcast noon must skip the sun pass and remove the wall shadow");
    renderer.setWeather({});
    renderer.setDayNightLighting(viewer::dayNightLighting(12));
    renderer.render(camera, 230, {}, {}, countPass);
    require(passes == 1 && brightness(camera, middle) + 35 < brightness(camera, west),
            "Direct sun and caster selection must resume when the storm clears");
    for (const auto hour : {0.0, 6.0, 18.0}) {
        require(std::abs(sample(hour, false, middle) - sample(hour, true, middle)) < 2,
                "Night and the horizon must not sample stale daylight shadows");
        GLint viewport[4]{};
        glGetIntegerv(GL_VIEWPORT, viewport);
        require(viewport[2] == width && viewport[3] == height && !glIsEnabled(GL_POLYGON_OFFSET_FILL),
                "Skipping sunlight must preserve the color pass GL state");
    }
    require(sample(9, false, west) - sample(9, true, west) > 35,
            "Sun shadows must resume after night");
    viewer::Renderer::checkErrors("moving sun regression");
}

void checkResolutionSwitch() {
    viewer::Renderer renderer(scene(false),VIEWER_SHADER_DIR);renderer.resize(width,height);
    renderer.setFlashlight(false);
    renderer.setLighting(lighting());renderer.setHaze(false);renderer.setGroundFog(false);
    require(renderer.sunShadowResolution()==3072,"Sunlight map must default to 3072");
    const auto camera=cameraAt({0,4,2});
    std::vector<unsigned char> original(width*height*4),restored(original.size());
    bool captured=false;
    for(const auto resolution:{2048,1024,3072,2048}) {
        renderer.setSunShadowResolution(resolution);renderer.render(camera);
        require(renderer.sunShadowResolution()==resolution,"Selected resolution was not retained");
        GLint active=0,w=0,h=0;glGetIntegerv(GL_ACTIVE_TEXTURE,&active);glActiveTexture(GL_TEXTURE3);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&w);
        glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&h);glActiveTexture(static_cast<GLenum>(active));
        require(w==resolution && h==resolution,"Actual sunlight depth target has the wrong dimensions");
        require(brightness(camera,{3,0,0})-brightness(camera,{1,0,0})>50,"Resolution change lost caster shadow");
        if(resolution==2048) {
            glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,restored.data());
            if(!captured) {original=restored;captured=true;}
            else require(original==restored,"Resolution round trip did not restore original capture");
        }
    }
    bool rejected=false;try{renderer.setSunShadowResolution(0);}catch(const std::invalid_argument&){rejected=true;}
    require(rejected && renderer.sunShadowResolution()==2048,"Invalid resize replaced the working map");
    viewer::Renderer::checkErrors("shadow resolution switch");
}

void checkScene(bool masked, bool unlit, bool blended = false) {
    auto model = scene(masked, unlit);
    if (blended) model.materials[1].alphaMode = "BLEND";
    auto camera = cameraAt({0, 4, 2});
    const viewer::Frustum cameraFrustum(camera.projection(static_cast<float>(width) / height) * camera.view());
    require(!cameraFrustum.intersects({-2, 2, 3}, {2, 4, 3}), "Fixture caster must be outside the camera view");
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setLighting(lighting());
    renderer.setFlashlight(false);
    renderer.setHaze(false); // Isolate shadow brightness from distance haze.
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    renderer.setShadows(false);
    renderer.render(camera);
    const float baseline = brightness(camera, {1, 0, 0});
    renderer.setShadows(true);
    renderer.render(camera);
    const float shadow = brightness(camera, {1, 0, 0});
    const float left = brightness(camera, {-1, 0, 0});
    renderer.setSunReceiverCulling(true);
    renderer.render(camera);
    require(brightness(camera,{1,0,0}) == shadow && brightness(camera,{-1,0,0}) == left,
            "Receiver culling lost the shadow of an offscreen caster");
    require(!glIsEnabled(GL_SCISSOR_TEST), "Sun scissor leaked into the camera pass");
    if (unlit || blended) require(std::abs(baseline - shadow) < 2,
        "Unlit receivers and blended casters must not add ground shadows");
    else {
        require(baseline - shadow > 50, "An offscreen caster must shadow the visible ground");
        require(shadow > 60, "Ambient light must remain in shadow");
        if (masked) require(left - shadow > 50, "Transparent alpha-mask pixels must not cast shadows");
        else require(std::abs(left - shadow) < 3, "Opaque wall should shadow both sides");
    }
    require(!glIsEnabled(GL_POLYGON_OFFSET_FILL), "Shadow pass leaked polygon offset into color rendering");
    GLint viewport[4]{};
    glGetIntegerv(GL_VIEWPORT, viewport);
    require(viewport[2] == width && viewport[3] == height, "Shadow pass leaked its viewport");
    if (!unlit && !blended) {
        camera = cameraAt({0, 90, 52});
        renderer.render(camera);
        const float faded = brightness(camera, {1, 0, 0});
        require(faded > shadow + 15 && faded < baseline - 15,
                "Receivers inside the fade band must have partial shadows");
    }
    // Move the same receiver past the fade range without moving the scene.
    camera = cameraAt({0, 140, 81});
    renderer.render(camera);
    const float farLit = brightness(camera, {1, 0, 0});
    require(std::abs(farLit - baseline) < 3, "Far receivers must remain lit beyond the shadow distance");
    renderer.resize(320, 240);
    renderer.render(camera);
    renderer.resize(width, height);
    renderer.render(camera);
    viewer::Renderer::checkErrors("shadow scene regression");
}

void checkObjectPresets(GLFWwindow* window, bool switchDisplay) {
    auto model = scene(false);
    model.draws.pop_back(); model.primitives.pop_back();
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer boxes(physics);
    boxes.add({0, 3, 3}, {4, 2, 1});
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height); renderer.setLighting(lighting());
    renderer.setFlashlight(false);
    renderer.setHaze(false); renderer.setGroundFog(false); renderer.updateBoxes(boxes);
    const auto view = cameraAt({0, 4, 2});
    renderer.setShadowCasters(viewer::ShadowCasters::None); renderer.render(view);
    const auto clear = brightness(view, {0, 0, 0});
    for (const auto preset : {viewer::ShadowCasters::Buildings, viewer::ShadowCasters::Trees, viewer::ShadowCasters::Npcs}) {
        renderer.setShadowCasters(preset); renderer.render(view);
        require(std::abs(brightness(view, {0, 0, 0}) - clear) < 3, "Lower shadow presets must exclude object casters");
    }
    renderer.setShadowCasters(viewer::ShadowCasters::Objects); renderer.render(view);
    require(clear - brightness(view, {0, 0, 0}) > 40, "Objects preset must include prop shadows");
    // --no-tree-shadows leaves the box casting. No menu preset describes
    // that combination, so an unrelated edit must not reapply the slider.
    renderer.setTreeShadows(false);
    using viewer::WindowMode;
    using viewer::OpenGLVersion;
    viewer::RuntimeGraphicsSettings overrides(window, renderer, model, {WindowMode::Windowed});
    auto edit = overrides.settings();
    edit.sunShadowResolution = 2048;
    overrides.apply(edit);
    renderer.render(view);
    require(clear - brightness(view, {0, 0, 0}) > 40, "Changing sun resolution disabled object shadows");
    edit.shadowCasters = viewer::ShadowCasters::Trees;
    overrides.apply(edit);
    renderer.render(view);
    require(std::abs(clear - brightness(view, {0, 0, 0})) < 3, "Changing the caster preset must replace individual overrides");
    viewer::GraphicsSettings startup;
    startup.windowMode = WindowMode::Windowed;
    startup.openGLVersion = OpenGLVersion::GL33;
    startup.distantScenery = viewer::distantSceneryDisabledIndex;
    startup.shadowCasters = viewer::ShadowCasters::Trees;
    startup.sunShadowResolution = 1024;
    viewer::applyRendererSettings(renderer, model, startup);
    viewer::RuntimeGraphicsSettings graphics(window, renderer, model, startup);
    auto settings = graphics.settings();
    require(settings.distantScenery == viewer::distantSceneryDisabledIndex &&
            settings.shadowCasters == viewer::ShadowCasters::Trees && settings.sunShadowResolution == 1024,
            "Live settings must reflect the initial scenery and shadow choices");
    for (const int pixels : {2048, 3072, 1024}) {
        settings.sunShadowResolution = pixels;
        graphics.apply(settings);
        require(renderer.sunShadowResolution() == pixels && graphics.settings().sunShadowResolution == pixels &&
                renderer.shadowCasters() == viewer::ShadowCasters::Trees,
                "Changing sun shadow resolution must apply live and preserve shadow casters");
    }
    require(settings.cosmeticDetail == viewer::CosmeticDetail::Cached, "Graphics must reflect the active world shading cache");
    require(!settings.skipHighestDetail, "Highest-detail restriction must default off");
    int originalWidth, originalHeight; glfwGetWindowSize(window, &originalWidth, &originalHeight);
    for (int i = 0; i < 3; ++i) {
        settings.resolution = i; graphics.apply(settings);
        require(graphics.renderSize() == viewer::renderResolutions[i], "Render-resolution selection must apply at runtime");
        int currentWidth, currentHeight; glfwGetWindowSize(window, &currentWidth, &currentHeight);
        require(currentWidth == originalWidth && currentHeight == originalHeight, "Render resolution must not resize the native GUI window");
    }
    settings.windowMode = WindowMode::Fullscreen;
    graphics.apply(settings);
    require(graphics.settings().windowMode == WindowMode::Fullscreen && !glfwGetWindowMonitor(window),
            "Hidden fullscreen must not occupy a monitor");
    settings.windowMode = WindowMode::Windowed; graphics.apply(settings);
    require(glfwGetCurrentContext() == window, "Changing display settings must preserve the GL context");
    auto& queue = renderer.frameQueue();
    require(settings.gpuQueueLimit == 0 && settings.predictiveScenery, "Unexpected scenery or queue defaults");
    settings.predictiveScenery = false;
    for (const int limit : {3, 1, 2, 0, 3}) {
        settings.gpuQueueLimit = limit;
        graphics.apply(settings);
        require(queue.limit() == limit && !renderer.predictiveSceneryEnabled(), "Pacing must apply live");
        // Wrap the fence ring and change the limit with frames outstanding.
        for (int i = 0; i < 7; ++i) {
            queue.waitForSlot();
            glClear(GL_COLOR_BUFFER_BIT);
            queue.markSubmitted();
            glFlush();
        }
    }
    viewer::Renderer::checkErrors("live frame queue changes");
    settings.sceneryAtlas = true;
    settings.distantScenery = 0;
    graphics.apply(settings);
    require(renderer.sceneryAtlasEnabled() && renderer.distantSceneDistance() == 250, "Atlas selection must apply live");
    graphics.syncDistantScenery(false);
    require(graphics.settings().openGLVersion == startup.openGLVersion && viewer::currentOpenGLTarget == OpenGLVersion::GL33,
            "F7 must preserve the startup preference and shader target");
    require(!renderer.distantSceneCacheEnabled() && renderer.sceneryAtlasEnabled(), "F7 must preserve the cache type");
    require(renderer.worldShadingCacheEnabled(), "F7 must leave nearby shading enabled");
    graphics.syncDistantScenery(true);
    require(renderer.distantSceneCacheEnabled() && renderer.sceneryAtlasEnabled(), "F7 must restore the selected cache");
    require(queue.limit() == 3 && !renderer.predictiveSceneryEnabled(), "F7 must preserve queue and prediction settings");
    settings = graphics.settings();
    for (auto detail : {viewer::CosmeticDetail::Full, viewer::CosmeticDetail::Low, viewer::CosmeticDetail::Off}) {
        settings.cosmeticDetail = detail;
        graphics.apply(settings);
        require(renderer.cosmeticDetail() == detail && !renderer.worldShadingCacheEnabled() &&
                renderer.sceneryAtlasEnabled() && renderer.distantSceneCacheEnabled(),
                "Switching cosmetic detail must preserve the distant atlas");
    }
    graphics.apply(viewer::GraphicsSettings{});
    const auto restored = graphics.settings();
    require(restored.windowMode == WindowMode::Maximized &&
            restored.resolution == 1 && restored.distantScenery == viewer::distantSceneryShortcutIndex &&
            renderer.distantSceneCacheEnabled() && !renderer.sceneryAtlasEnabled() && renderer.worldShadingCacheEnabled() &&
            renderer.predictiveSceneryEnabled() && queue.limit() == 0 &&
            restored.shadowCasters == viewer::ShadowCasters::Objects && !restored.skipHighestDetail &&
            restored.sunShadowResolution == 3072 && renderer.sunShadowResolution() == 3072,
            "Reset must apply every graphics default");
    const auto desktop = *glfwGetVideoMode(glfwGetPrimaryMonitor());
    if (switchDisplay) {
        settings.windowMode = WindowMode::Windowed; graphics.apply(settings);
        glfwShowWindow(window); glfwPollEvents();
        settings.windowMode = WindowMode::Maximized; graphics.apply(settings);
        glfwPollEvents();
        require(!glfwGetWindowMonitor(window) && glfwGetWindowAttrib(window, GLFW_DECORATED),
                "Maximized mode must keep the window decorations without owning the monitor");
        requireMaximized(window);
        settings.windowMode = WindowMode::Windowed; graphics.apply(settings);
        requireWindowed(window, originalWidth, originalHeight);
        int x, y;
        glfwGetWindowPos(window, &x, &y);
        settings.windowMode = WindowMode::Fullscreen; graphics.apply(settings);
        requireFullscreen(window, desktop);
        settings.windowMode = WindowMode::Maximized; graphics.apply(settings);
        requireMaximized(window);
        settings.windowMode = WindowMode::Fullscreen; graphics.apply(settings);
        requireFullscreen(window, desktop);
        settings.windowMode = WindowMode::Windowed; graphics.apply(settings);
        glfwPollEvents();
        requireWindowed(window, originalWidth, originalHeight);
        int restoredX, restoredY;
        glfwGetWindowPos(window, &restoredX, &restoredY);
        require(restoredX == x && restoredY == y, "Fullscreen lost the original window position");
        require(glfwGetCurrentContext() == window, "Fullscreen changes must preserve the graphics context");
        glfwHideWindow(window);
    }
    for (auto mode : {WindowMode::Maximized, WindowMode::Fullscreen}) {
        std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> startupWindow(
            viewer::createApplicationWindow({960, 540}, "Display startup regression", mode, !switchDisplay), glfwDestroyWindow);
        auto* handle = startupWindow.get();
        require(handle != nullptr, "Cannot create startup window");
        require(bool(glfwGetWindowAttrib(handle, GLFW_VISIBLE)) == switchDisplay, "Hidden startup must remain hidden");
        if (!switchDisplay) {
            require(!glfwGetWindowMonitor(handle), "Hidden startup must not occupy a monitor");
            requireWindowSize(handle, desktop.width, desktop.height, "Hidden startup must retain desktop-sized captures");
        } else if (mode == WindowMode::Maximized) {
            require(!glfwGetWindowMonitor(handle) && glfwGetWindowAttrib(handle, GLFW_DECORATED),
                    "Maximized startup must keep window decorations without owning the monitor");
            requireMaximized(handle);
        } else requireFullscreen(handle, desktop);
        startup.windowMode = mode;
        startup.resolution = 0;
        viewer::RuntimeGraphicsSettings startupGraphics(handle, renderer, model, startup);
        require(startupGraphics.settings().windowMode == mode, "Runtime settings must recognize the startup display mode");
        if (switchDisplay) {
            auto startupSettings = startupGraphics.settings();
            startupSettings.windowMode = WindowMode::Windowed; startupGraphics.apply(startupSettings);
            requireWindowed(handle, 960, 540);
        }
    }
}

void checkTerrainCaster() {
    // The ground at the camera is flat. A sun-facing bank behind the camera
    // intersects the ray from the origin to the sun at (0,4,4).
    auto model = scene(false);
    model.primitives[1] = quad({{{-2,6,0}, {-2,0,3}, {2,0,3}, {2,6,0}}},
                               glm::normalize(glm::vec3(0,1,2)), 0);
    model.draws[1] = {1, glm::translate(glm::mat4(1), {0,0,3}), "terrain_bank"};
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setFlashlight(false);
    renderer.setLighting(lighting());
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.setSunReceiverCulling(true);
    renderer.resize(width, height);
    const auto camera = cameraAt({0,4,2});
    renderer.setShadows(false);
    renderer.render(camera);
    const auto clear = brightness(camera, {0,0,0});
    renderer.setShadows(true);
    renderer.render(camera);
    require(clear > brightness(camera, {0,0,0}) + 50, "Offscreen terrain bank lost its shadow");
    viewer::Renderer::checkErrors("sun terrain bank");
}

void checkTreeCaster() {
    auto model = scene(true);
    viewer::TreeLayer trees;
    viewer::TreeAsset asset;
    asset.model.materials.push_back(model.materials[1]);
    asset.model.materials[0].unlit = true;
    asset.model.images = std::move(model.images);
    asset.model.textures = std::move(model.textures);
    asset.model.primitives.push_back(model.primitives[1]);
    asset.model.primitives[0].material = 0;
    const auto node = glm::translate(glm::mat4(1), {2, 0, 0});
    asset.model.draws.push_back({0, node, "masked-tree-card"});
    trees.assets.push_back(std::move(asset));
    // Compose an asset node with an authoritative mirrored/sheared instance.
    // The combined card occupies X=[-2,2], Y=[2,4], Z=3; its opaque half is X<0.
    viewer::TreeInstance tree;
    tree.transform[0].x = -1;
    tree.transform[2].x = 0.3f;
    tree.transform[3].x = 1.1f;
    tree.boundsMin = {-2, 2, 3};
    tree.boundsMax = {2, 4, 3};
    trees.instances.push_back(tree);
    tree.transform[3].x += 1000;
    tree.boundsMin.x += 1000;
    tree.boundsMax.x += 1000;
    trees.instances.push_back(tree);
    model.draws.pop_back();
    model.primitives.pop_back();

    viewer::Renderer renderer(model, VIEWER_SHADER_DIR, &trees);
    renderer.setFlashlight(false);
    renderer.setLighting(lighting());
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    const auto view = cameraAt({0, 4, 2});
    renderer.setTreeShadows(false);
    renderer.render(view);
    const float clear = brightness(view, {-1, 0, 0});
    renderer.setTreeShadows(true);
    renderer.render(view);
    const float shadow = brightness(view, {-1, 0, 0});
    require(clear - shadow > 50, "An offscreen instanced tree must cast onto visible ground");
    require(brightness(view, {1, 0, 0}) - shadow > 50,
            "Tree alpha-mask holes must stay open in the shadow map after node/instance transforms");
    require(renderer.treeStats().visible == 0 && renderer.treeStats().drawCalls == 0,
            "Tree shadow casters must not contaminate color visibility statistics");

    // A different color population must overwrite the shadow instance buffer.
    // Tree texels stay unlit, rather than receiving their own cast shadows.
    const auto treeView = cameraAt({0, 5, 6});
    renderer.render(treeView);
    const float treeColor = brightness(treeView, {-1, 2.5f, 3});
    require(treeColor > 250 && renderer.treeStats().visible == 1 && renderer.treeStats().drawCalls == 1,
            "Visible trees must retain unlit colors and asset batching after the shadow pass");
    renderer.setShadows(false);
    renderer.render(treeView);
    require(std::abs(brightness(treeView, {-1, 2.5f, 3}) - treeColor) < 2,
            "Trees must cast shadows without receiving them");
    renderer.setShadows(true);
    renderer.render(view);
    require(std::abs(brightness(view, {-1, 0, 0}) - shadow) < 3,
            "Camera movement must not publish color instances into the tree shadow pass");
    renderer.setTreeCulling(false);
    renderer.render(view);
    require(std::abs(brightness(view, {-1, 0, 0}) - shadow) < 3 &&
            renderer.treeStats().visible == 2 && renderer.treeStats().drawCalls == 1,
            "Disabling color tree culling must preserve independently culled shadows and batching");
    renderer.setTreeShadows(false);
    renderer.render(view);
    require(std::abs(brightness(view, {-1, 0, 0}) - clear) < 3,
            "The tree shadow comparison toggle must restore clear ground");
    renderer.setShadowCasters(viewer::ShadowCasters::Buildings); renderer.render(view);
    require(std::abs(brightness(view, {-1, 0, 0}) - clear) < 3, "Buildings preset must exclude tree casters");
    renderer.setShadowCasters(viewer::ShadowCasters::Trees); renderer.render(view);
    require(std::abs(brightness(view, {-1, 0, 0}) - shadow) < 3, "Trees preset must include tree casters");
    GLboolean depthWrite = GL_FALSE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    require(depthWrite && !glIsEnabled(GL_POLYGON_OFFSET_FILL),
            "Tree shadow rendering must retain color depth writes and restore polygon offset");

    // At twilight a static tree uses the same program for both light maps
    // and its camera pass. Neither shadow pass may leave it in depth mode.
    auto twilight = viewer::dayNightLighting(12);
    twilight.sun = lighting();
    twilight.nightBlend = .5f;
    renderer.setTreeCulling(true);
    renderer.setDayNightLighting(twilight);
    renderer.setFlashlight(true);
    renderer.setFlashlightShadows(true);
    renderer.render(treeView);
    const float twilightColor = brightness(treeView, {-1, 2.5f, 3});
    require(renderer.sceneStats().sunTrees == 1 && renderer.treeStats().visible == 1 && twilightColor > 200,
            "Tree shadow passes lost the static tree color or caster");
    renderer.setTreeShadows(false);
    renderer.render(treeView);
    require(std::abs(brightness(treeView, {-1, 2.5f, 3}) - twilightColor) < 2,
            "Casting shadows changed the visible tree at twilight");

    // Only the shadow of this offscreen tree can move on the receiver.
    viewer::Renderer windy(model, VIEWER_SHADER_DIR, &trees, nullptr, nullptr, nullptr, true);
    windy.setFlashlight(false);
    windy.setLighting(lighting());
    windy.setHaze(false);
    windy.setGroundFog(false);
    windy.resize(width, height);
    const auto shadowEdge = [&](double time) {
        windy.render(view, time);
        require(windy.treeStats().visible == 0, "Wind brought the offscreen caster into view");
        require(brightness(view, {1, 0, 0}) - brightness(view, {-1, 0, 0}) > 50,
                "Wind lost the masked tree shadow");
        return brightness(view, {0, 0, 0});
    };
    require(std::abs(shadowEdge(1.2) - shadowEdge(3.2)) > 10, "Tree shadow stayed still in the wind");
    viewer::Renderer::checkErrors("tree shadow regression");

    // Overlap enough offscreen cards to exercise the receiver mask. Compare
    // against the full map, including the transparent half of the same card.
    model.draws.front().name = "terrain";
    const auto nearTree = trees.instances.front();
    trees.instances.assign(256, nearTree);
    viewer::Renderer dense(model, VIEWER_SHADER_DIR, &trees);
    dense.setFlashlight(false);
    dense.setLighting(lighting());
    dense.setHaze(false);
    dense.setGroundFog(false);
    dense.resize(width, height);
    dense.setSunShadowResolution(2048);
    std::vector<unsigned char> reference(width*height*4), cropped(reference.size());
    dense.render(view);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,reference.data());
    dense.setSunReceiverCulling(true);
    dense.render(view);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,cropped.data());
    require(dense.sceneStats().sunTrees == trees.instances.size() && reference == cropped &&
            brightness(view,{1,0,0}) - brightness(view,{-1,0,0}) > 50,
            "Dense caster mask changed offscreen shadows or ground coverage");
    const auto readSun = [] {
        std::vector<float> depth(2048*2048);
        glActiveTexture(GL_TEXTURE3);
        glGetTexImage(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
        glActiveTexture(GL_TEXTURE0);
        return depth;
    };
    const auto depth = readSun();
    require(depth.front() == 0.f, "Dense sun map must reject fragments outside the footprint");
    const auto light = viewer::sunShadowView(view.position(),lighting().direction,2048);
    const auto ground = glm::vec2(light.projectionView()*glm::vec4(1,0,0,1));
    const auto sample = glm::ivec2((ground+1.f)*1024.f);
    const float groundDepth = depth[sample.y*2048+sample.x];
    require(groundDepth > 0.f && groundDepth < 1.f, "Opaque terrain must still write sun depth");
    dense.setTreeShadows(false);
    dense.render(view);
    require(readSun().front() == 1.f && brightness(view,{-1,0,0}) > shadow+50,
            "Disabling tree shadows left stale mask depth");
    viewer::Renderer::checkErrors("dense tree receiver mask");
}

void checkAnimatedCaster() {
    auto model = scene(false);
    model.draws.pop_back();
    model.primitives.pop_back();
    viewer::ZombieLayer layer;
    viewer::AnimatedModel asset;
    asset.model.primitives.push_back(quad({{{-2, 2, 3}, {2, 2, 3}, {2, 4, 3}, {-2, 4, 3}}}, {0, 0, 1}, 0));
    viewer::Material material;
    material.doubleSided = true;
    asset.model.materials.push_back(material);
    asset.duration = 1;
    asset.frameCount = 2;
    asset.skeleton.resize(1);
    viewer::AnimatedPrimitive animation;
    for (int frame = 0; frame < 2; ++frame)
        for (const auto& vertex : asset.model.primitives.front().vertices)
            animation.frames.push_back({glm::vec4(vertex.position + glm::vec3(frame * 6, 0, 0), 1),
                                        glm::vec4(vertex.normal, 0)});
    asset.walkClip = viewer::BakedAnimationClip{"walk", 1, 2, 2, {}};
    asset.runClip = viewer::BakedAnimationClip{"running", 1, 2, 4, {}};
    for (int frame : {0, 1, 1, 0})
        for (const auto& vertex : asset.model.primitives.front().vertices)
            animation.frames.push_back({glm::vec4(vertex.position + glm::vec3(frame * 6, 0, 0), 1),
                                        glm::vec4(vertex.normal, 0)});
    animation.skinning.resize(4);
    for (auto& skin : animation.skinning) skin.weights[0] = 1;
    asset.animation.push_back(animation);
    layer.assets.push_back(asset);
    layer.instances.emplace_back();
    // A distant instance is compacted out of the shadow pass while preserving
    // the asset's live-skinning palette offsets and full color population.
    layer.instances.emplace_back();
    layer.instances.back().transform = glm::translate(glm::mat4(1), {1000, 0, 0});
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR, nullptr, &layer);
    renderer.setFlashlight(false);
    renderer.setLighting(lighting());
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    const auto camera = cameraAt({0, 4, 2});
    renderer.render(camera, 0);
    const float idleShadow = brightness(camera, {0, 0, 0});
    renderer.render(camera, 0.5);
    const float idleLit = brightness(camera, {0, 0, 0});
    require(idleLit - idleShadow > 50, "Baked animation must move its cast shadow with the visible pose");
    renderer.setShadowCasters(viewer::ShadowCasters::Trees); renderer.render(camera, 0);
    require(std::abs(brightness(camera, {0, 0, 0}) - idleLit) < 3, "Trees preset must exclude zombie casters");
    renderer.setShadowCasters(viewer::ShadowCasters::Npcs); renderer.render(camera, 0);
    require(std::abs(brightness(camera, {0, 0, 0}) - idleShadow) < 3, "NPC preset must include zombie casters");
    {
        viewer::DogLayer dogs;
        dogs.assets.push_back(layer.assets.front()); dogs.lodAssets.resize(1);
        dogs.assetBounds.push_back({{-2, 2, 3}, {8, 4, 3}}); dogs.instances.resize(1);
        viewer::Renderer dogRenderer(model, VIEWER_SHADER_DIR, nullptr, nullptr, nullptr, &dogs);
        dogRenderer.setFlashlight(false);
        dogRenderer.resize(width, height); dogRenderer.setLighting(lighting());
        dogRenderer.setHaze(false); dogRenderer.setGroundFog(false);
        dogRenderer.setShadowCasters(viewer::ShadowCasters::Trees); dogRenderer.render(camera, 0);
        const auto clearDog = brightness(camera, {0, 0, 0});
        dogRenderer.setShadowCasters(viewer::ShadowCasters::Npcs); dogRenderer.render(camera, 0);
        require(clearDog - brightness(camera, {0, 0, 0}) > 50, "Dogs must join zombies in the NPC shadow group");
    }
    layer.instances[0].walking = true;
    layer.markRenderChanged(0, false);
    renderer.updateZombies(layer);
    renderer.render(camera, 0.5);
    require(std::abs(brightness(camera, {0, 0, 0}) - idleShadow) < 3, "Walk shadow must use the selected clip and local clock");
    layer.instances[0].walkSeconds = 0.5;
    layer.markRenderChanged(0, false);
    renderer.updateZombies(layer);
    renderer.render(camera, 0);
    require(std::abs(brightness(camera, {0, 0, 0}) - idleLit) < 3, "Authored walking must move its shadow independently of idle time");
    layer.instances[0].running = true;
    layer.markRenderChanged(0, false);
    renderer.updateZombies(layer);
    renderer.render(camera, 0.5);
    require(std::abs(brightness(camera, {0, 0, 0}) - idleShadow) < 3, "Run shadow must use its own frame range");
    layer.instances[0].walking = false;
    layer.setRagdollPalette(0, {glm::mat4(1)});
    renderer.updateZombies(layer);
    renderer.render(camera, 0.5);
    require(std::abs(brightness(camera, {0, 0, 0}) - idleShadow) < 3, "Live ragdoll skinning must cast the live pose");
    require(renderer.zombiePaletteStats().needed == 1 && renderer.zombiePaletteStats().uploaded == 1,
            "A shadow-only ragdoll must upload its palette before the caster draw");
    renderer.render(camera, 0.5);
    require(renderer.zombiePaletteStats().uploaded == 0 &&
            std::abs(brightness(camera, {0, 0, 0}) - idleShadow) < 3,
            "A retained shadow-only palette must keep casting without another upload");
    layer.setRagdollPalette(0, {glm::translate(glm::mat4(1), {6, 0, 0})});
    renderer.updateZombies(layer);
    renderer.render(camera, 0);
    require(std::abs(brightness(camera, {0, 0, 0}) - idleLit) < 3, "Ragdoll shadow must follow the bone transforms");
    require(renderer.zombieCount() == 2 && renderer.zombieVisibleCount() == 0 && renderer.zombieDrawCalls() == 0,
            "Offscreen zombie casters must shadow the ground independently of camera culling");
    viewer::Renderer::checkErrors("animated shadow regression");
}

enum class FlashlightCaster { Opaque, Masked, Blended, Zombie, Door, Tree };
void checkFlashlight(FlashlightCaster kind, bool unlit = false, const std::string& capture = {}) {
    const bool masked = kind == FlashlightCaster::Masked || kind == FlashlightCaster::Tree;
    const bool blended = kind == FlashlightCaster::Blended;
    const bool zombie = kind == FlashlightCaster::Zombie;
    const bool tree = kind == FlashlightCaster::Tree;
    const bool door = kind == FlashlightCaster::Door;
    viewer::Camera camera;
    camera.setPosition({0, 1.7f, 0});
    camera.look(0, 200); // Horizontal, looking along -Z.
    viewer::Model model;
    viewer::Material receiver;
    receiver.baseColor = {0.15f, 0.15f, 0.15f, 1};
    receiver.unlit = unlit;
    model.materials.push_back(receiver);
    model.materials.push_back(scene(masked).materials[1]);
    if (masked) {
        auto mask = scene(true);
        model.images = std::move(mask.images);
        model.textures = std::move(mask.textures);
    }
    if (blended) model.materials[1].alphaMode = "BLEND";
    model.primitives.push_back(quad({{{-3, 0, -5}, {3, 0, -5}, {3, 4, -5}, {-3, 4, -5}}}, {0, 0, 1}, 0));
    model.draws.push_back({0, glm::mat4(1), "receiver"});
    const auto caster = quad({{{-.12f, 1.45f, -1}, {.12f, 1.45f, -1}, {.12f, 1.85f, -1}, {-.12f, 1.85f, -1}}}, {0, 0, 1}, 1);
    viewer::ZombieLayer layer;
    if (zombie) {
        viewer::AnimatedModel asset;
        asset.frameCount = 2;
        asset.duration = 1;
        asset.skeleton.resize(1);
        asset.model.materials.push_back(model.materials[1]);
        auto mesh = caster;
        mesh.material = 0;
        asset.model.primitives.push_back(mesh);
        viewer::AnimatedPrimitive animation;
        for (const auto& vertex : mesh.vertices) {
            animation.frames.push_back({glm::vec4(vertex.position, 1), glm::vec4(vertex.normal, 0)});
            viewer::SkinningVertex skin;
            skin.weights[0] = 1;
            animation.skinning.push_back(skin);
        }
        const auto frame = animation.frames;
        animation.frames.insert(animation.frames.end(), frame.begin(), frame.end());
        asset.animation.push_back(animation);
        layer.assets.push_back(asset);
        layer.instances.emplace_back();
        layer.setRagdollPalette(0, {glm::mat4(1)});
    } else if (!tree) {
        model.primitives.push_back(caster);
        model.draws.push_back({1, glm::mat4(1), door ? "building_test_doors" : "caster"});
        if (door) {
            model.draws.back().detailDistance = 120;
            model.draws.back().detailGroup = "building_test";
            // The original closed shell must not block light through an opened
            // detailed door. Sun shadows intentionally retain that shell.
            model.draws.push_back({1, glm::mat4(1), "building_test_walls", 120, true, "building_test"});
        }
    }
    viewer::TreeLayer trees;
    if (tree) {
        viewer::TreeAsset asset;
        asset.model.materials.push_back(model.materials[1]);
        asset.model.materials[0].unlit = true;
        asset.model.images = model.images;
        asset.model.textures = model.textures;
        auto mesh = caster;
        mesh.material = 0;
        asset.model.primitives.push_back(mesh);
        asset.model.draws.push_back({0, glm::mat4(1), "tree"});
        trees.assets.push_back(std::move(asset));
        viewer::TreeInstance instance;
        instance.boundsMin = {-.12f, 1.45f, -1};
        instance.boundsMax = {.12f, 1.85f, -1};
        trees.instances.push_back(instance);
    }
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    std::unique_ptr<viewer::DoorLayer> doors;
    if (door) doors = std::make_unique<viewer::DoorLayer>(viewer::prepareDoorPanels(model), physics);
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR, tree ? &trees : nullptr, zombie ? &layer : nullptr);
    renderer.setNight(true);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    renderer.resize(width, height);
    // The shadow lies to the left of the camera-visible caster because the
    // lamp is held to the right. Test a receiver the camera sees directly.
    const glm::vec3 opaque{-1.0f, 1.7f, -5}, hole{-1.6f, 1.7f, -5};
    // The initial baseline also verifies that flashlight shadows default off.
    renderer.render(camera);
    const auto clear = brightness(camera, opaque), clearHole = brightness(camera, hole);
    if (!capture.empty()) renderer.writeScreenshot(capture + ".off.ppm");
    if (kind == FlashlightCaster::Opaque && !unlit) {
        viewer::RuntimeGraphicsSettings graphics(glfwGetCurrentContext(), renderer, model, {viewer::WindowMode::Windowed});
        graphics.syncDistantScenery(true);
        renderer.render(camera);
        if (!capture.empty()) renderer.writeScreenshot(capture + ".scenery.ppm");
        require(std::abs(clear - brightness(camera, opaque)) < 3, "F7 enabled flashlight shadows");
        graphics.syncDistantScenery(false);
        auto edit = graphics.settings();
        edit.shadowCasters = viewer::ShadowCasters::Buildings;
        graphics.apply(edit);
        renderer.render(camera);
        require(clear - brightness(camera, opaque) > 45, "Selecting a caster preset must enable flashlight shadows");
    }
    renderer.setFlashlightShadows(true);
    renderer.render(camera);
    const auto shadow = brightness(camera, opaque);
    if (!capture.empty()) renderer.writeScreenshot(capture + ".on.ppm");
    if (blended) require(std::abs(clear - shadow) < 3, "Blended surfaces must not cast flashlight shadows");
    else {
        require(clear - shadow > 45, "Flashlight must cast visible offset shadows, including onto unlit receivers");
        if (masked) require(std::abs(clearHole - brightness(camera, hole)) < 3,
                            "Transparent mask texels must leave flashlight shadows open");
        else require(clearHole - brightness(camera, hole) > 25, "Opaque caster must shadow both halves");
    }
    renderer.setFlashlight(false);
    renderer.render(camera);
    if (!capture.empty()) renderer.writeScreenshot(capture + ".disabled.ppm");
    require(clear - brightness(camera, opaque) > 45 && renderer.zombieRenderStats().flashlightTriangles == 0,
            "Flashlight off must remove both beam illumination and flashlight shadow draws");
    renderer.setFlashlight(true);
    renderer.render(camera);
    require(std::abs(shadow - brightness(camera, opaque)) < 3,
            "Re-enabling the flashlight must restore its shadowed illumination");
    if (zombie) {
        require(renderer.zombiePaletteStats().needed == 1 && renderer.zombiePaletteStats().uploaded == 0,
                "Camera and flashlight must share one retained ragdoll palette");
        auto twilight = viewer::dayNightLighting(12);
        twilight.nightBlend = .5f;
        renderer.setDayNightLighting(twilight);
        renderer.render(camera);
        require(renderer.zombieRenderStats().shadowTriangles == 2 && renderer.zombieRenderStats().flashlightTriangles == 2 &&
                renderer.zombiePaletteStats().needed == 1 && renderer.zombiePaletteStats().uploaded == 0,
                "Both lights and the camera must share a single palette during twilight");
        renderer.setNight(true);
        renderer.setZombieDrawDistance(0.01f);
        renderer.render(camera);
        require(renderer.zombieVisibleCount() == 0 && renderer.zombieRenderStats().flashlightTriangles == 2 &&
                renderer.zombiePaletteStats().needed == 1,
                "A camera-culled ragdoll must remain a flashlight caster");
        require(std::abs(shadow - brightness(camera, opaque)) < 3, "Shadow-only ragdoll must preserve its live pose");
        renderer.setZombieShadows(false);
        renderer.render(camera);
        require(renderer.zombiePaletteStats().needed == 0 && std::abs(clear - brightness(camera, opaque)) < 3,
                "Disabling zombie shadows must omit flashlight-only palettes");
    }
    if (tree) {
        renderer.setTreeShadows(false);
        renderer.render(camera);
        require(std::abs(clear - brightness(camera, opaque)) < 3, "Tree shadow toggle must include flashlight casting");
    }
    if (door) {
        const auto& panel = doors->panel(0);
        const auto freeEdge = panel.center + glm::cross(glm::vec3(0, 1, 0), panel.outward) * (panel.halfExtents.x * .9f);
        for (int step = 0; step < 180; ++step) {
            const auto point = glm::vec3(doors->transform(0) * glm::inverse(panel.closedTransform) * glm::vec4(freeEdge, 1));
            doors->applyForce(0, glm::cross(glm::vec3(0, -1, 0), point - panel.hinge) * 100.0f, point);
            physics->step(1.0f / 60);
        }
        require(doors->angle(0) > glm::radians(100.0f), "Fixture door must reach its open stop");
        renderer.updateDoors(*doors);
        renderer.render(camera);
        // The open panel now covers the first sample from the camera. Use
        // the other originally shadowed receiver, which remains camera-visible.
        require(std::abs(clearHole - brightness(camera, hole)) < 3,
                "Flashlight shadow must follow an opened door, excluding the original closed shell");
    }
    renderer.setShadows(false);
    renderer.render(camera);
    require(std::abs((door ? clearHole : clear) - brightness(camera, door ? hole : opaque)) < 3,
            "Global shadow toggle must disable flashlight shadows");
    require(!glIsEnabled(GL_POLYGON_OFFSET_FILL), "Flashlight must restore polygon offset state");
    GLint viewport[4]{};
    glGetIntegerv(GL_VIEWPORT, viewport);
    require(viewport[2] == width && viewport[3] == height, "Flashlight must restore the color viewport");
    if (kind == FlashlightCaster::Opaque) {
        renderer.setDayNightLighting(viewer::dayNightLighting(12));
        renderer.setShadows(true);
        renderer.setFlashlightShadows(true);
        renderer.render(camera);
        const auto blocked = brightness(camera, opaque);
        renderer.setFlashlightShadows(false);
        renderer.render(camera);
        require(brightness(camera, opaque) - blocked > 15,
                "Daylight flashlight shadows must block the beam on the receiver");
    }
    viewer::Renderer::checkErrors("flashlight shadow regression");
}

void checkReversedRoadDepth() {
    viewer::Model model;
    viewer::Material ground; ground.baseColor={1,0,0,1}; ground.unlit=true;
    viewer::Material road=ground; road.baseColor={0,1,0,1};
    model.materials={ground,road};
    for (const auto& entry : {std::pair<float,int>{0,0}, {.001f,1}}) {
        const float y=entry.first;
        model.primitives.push_back(quad({{{-50,y,-1500},{-50,y,1},{50,y,1},{50,y,-1500}}}, {0,1,0}, entry.second));
        model.draws.push_back({model.primitives.size()-1,glm::mat4(1),entry.second?"roads_asphalt":"terrain"});
    }
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    if (!renderer.reversedDepthSupported()) return;
    renderer.resize(width,height); renderer.setHaze(false); renderer.setGroundFog(false); renderer.setShadows(false);
    renderer.setSceneDepthMode(viewer::SceneDepthMode::Reversed32);
    for (float distance : {10.f,100.f,500.f,1000.f}) {
        viewer::Camera camera; camera.setPosition({0,1.7f,0});
        camera.setOrientation(-90,glm::degrees(std::atan2(.001f-1.7f,distance)-
            std::atan(1.f/(height*std::sqrt(3.f)))));
        renderer.render(camera);
        std::array<unsigned char,3> color{};
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glReadPixels(width/2,height/2,1,1,GL_RGB,GL_UNSIGNED_BYTE,color.data());
        require(color[1]>color[0]+50,"Reversed depth must distinguish a 1 mm road at distance");
        float depth=1;
        glReadPixels(width/2,height/2,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&depth);
        require(depth>0 && depth<.02f,"Camera depth must be stored with the reversed convention");
    }
    GLint clip=0, comparison=0;
    glGetIntegerv(GL_CLIP_DEPTH_MODE,&clip); glGetIntegerv(GL_DEPTH_FUNC,&comparison);
    require(clip==GL_NEGATIVE_ONE_TO_ONE && comparison==GL_LESS && !viewer::sceneReversedDepth,
            "Scene rendering must restore conventional depth for shadows, menus and other renderers");
    renderer.setSceneDepthMode(viewer::SceneDepthMode::Conventional24);
    renderer.render(cameraAt({0,5,5}));
    viewer::Renderer::checkErrors("reversed road depth and conventional restoration");
}

void checkRemoteFlashlights(const std::string& capture) {
    viewer::Model model;
    viewer::Material material; material.baseColor = {.2f, .2f, .2f, 1};
    model.materials.push_back(material);
    model.primitives.push_back(quad({{{-20, -10, -8}, {20, -10, -8}, {20, 12, -8}, {-20, 12, -8}}}, {0, 0, 1}, 0));
    model.draws.push_back({0, glm::mat4(1), "receiver"});
    viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.resize(width, height);
    renderer.setNight(true); renderer.setFlashlight(false);
    renderer.setHaze(false); renderer.setGroundFog(false); renderer.setShadows(false);
    viewer::Camera observer; observer.setPosition({0, 1.7f, 2}); observer.setOrientation(-90, 0);
    const glm::vec3 target{0, 1.7f, -8};
    renderer.render(observer);
    const float dark = brightness(observer, target);
    viewer::Camera remote; remote.setPosition({4, 1.7f, 0}); remote.setOrientation(-116.565f, 0);
    const auto first = viewer::flashlightView(remote);
    renderer.setRemoteFlashlights({first});
    renderer.render(observer);
    const float lit = brightness(observer, target);
    require(lit - dark > 35, "Remote beam must light world surfaces while the observer's flashlight is off");
    require(std::abs(brightness(observer, {6, 1.7f, -8}) - dark) < 3,
            "Remote flashlight must remain a cone rather than an omnidirectional light");
    if (!capture.empty()) renderer.writeScreenshot(capture + "-remote-flashlight.ppm");
    remote.setPosition({-4, 1.7f, 0}); remote.setOrientation(-63.435f, 0);
    renderer.setRemoteFlashlights({first, viewer::flashlightView(remote)});
    renderer.render(observer);
    require(brightness(observer, target) - lit > 15, "Overlapping remote beams must add illumination");
    remote.setOrientation(90, 0);
    renderer.setRemoteFlashlights({viewer::flashlightView(remote)});
    renderer.render(observer);
    require(std::abs(brightness(observer, target) - dark) < 3, "Turning away must remove remote illumination");
    remote.setPosition({0, 1.7f, 40}); remote.setOrientation(-90, 0);
    renderer.setRemoteFlashlights({viewer::flashlightView(remote)});
    renderer.render(observer);
    require(std::abs(brightness(observer, target) - dark) < 3, "Remote beam must stop beyond its 40 m range");
    renderer.setRemoteFlashlights({first});
    renderer.setDayNightLighting(viewer::dayNightLighting(12)); renderer.render(observer);
    const float day = brightness(observer, target);
    if (!capture.empty()) renderer.writeScreenshot(capture + "-remote-noon.ppm");
    renderer.setRemoteFlashlights({}); renderer.render(observer);
    require(day - brightness(observer, target) > 15, "Remote flashlights must illuminate the target at noon");
    renderer.setNight(true); renderer.render(observer);
    require(std::abs(brightness(observer, target) - dark) < 3, "Removing remote players must clear their lighting uniforms");
    viewer::Renderer::checkErrors("remote flashlight regression");
}

void checkFlashlightWall(const std::string& capture) {
    // A flat wall far from the map origin used to show stripes as the
    // flashlight turned. With no blockers the beam must match shadows-off.
    const glm::vec3 offset(1782.35f,134.f,-1911.38f);
    viewer::Model model;
    auto& wall = model.materials.emplace_back();
    wall.doubleSided = true;
    wall.baseColor = {.09f,.09f,.09f,1};
    model.primitives.push_back(quad({{offset+glm::vec3(-16,-16,0),offset+glm::vec3(16,-16,0),
        offset+glm::vec3(16,16,0),offset+glm::vec3(-16,16,0)}},{0,0,1},0));
    model.draws.push_back({0,glm::mat4(1),"wall"});
    viewer::Renderer renderer(model,VIEWER_SHADER_DIR);
    renderer.resize(width,height);
    renderer.setNight(true);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    for (float angle : {0.f, 7.f, 16.f}) for (float distance : {1.f, 3.f, 7.f, 12.f, 18.f}) {
        viewer::Camera camera;
        camera.setPosition(offset+glm::vec3(0,0,distance));
        camera.setOrientation(-90+angle,0);
        const auto render = [&](bool shadows) {
            renderer.setFlashlightShadows(shadows);
            renderer.render(camera);
            std::vector<unsigned char> data(width*height*3);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,data.data());
            return data;
        };
        const auto clear = render(false);
        const auto lit = render(true);
        int dark = 0;
        for (std::size_t i=0; i<lit.size(); i+=3) if (lit[i]+4 < clear[i]) ++dark;
        require(clear[3*(width*(height/2)+width/2)] > 50, "Flashlight missed the test wall");
        require(dark < 10, "Unobstructed wall self-shadowed under the flashlight");
        if (!capture.empty() && angle==7 && distance==3)
            renderer.writeScreenshot(capture+"-flashlight-wall.ppm");
        viewer::Renderer::checkErrors("flat flashlight wall");
    }
}

void checkFlashlightRange() {
    viewer::Camera camera;
    camera.setPosition({0, 1.7f, 0});
    camera.look(0, 200);
    const auto light = viewer::flashlightView(camera);
    const glm::vec3 casterCenter{0, 1.7f, -1};
    std::array<float, 3> ratios{};
    std::size_t sample = 0;
    for (const float distance : {18.0f, 22.5f, 28.0f}) {
        // Follow one blocked light ray to receivers before, within, and beyond
        // the fade band. Their projected shadows stay visible beside the caster.
        const auto point = light.position + glm::normalize(casterCenter - light.position) * distance;
        viewer::Model model;
        viewer::Material material;
        material.baseColor = {.4f, .4f, .4f, 1};
        material.doubleSided = true;
        model.materials.push_back(material);
        model.primitives.push_back(quad({{point + glm::vec3(-2, -2, 0), point + glm::vec3(2, -2, 0),
                                          point + glm::vec3(2, 2, 0), point + glm::vec3(-2, 2, 0)}}, {0, 0, 1}, 0));
        model.primitives.push_back(quad({{{-.12f, 1.45f, -1}, {.12f, 1.45f, -1}, {.12f, 1.85f, -1}, {-.12f, 1.85f, -1}}}, {0, 0, 1}, 0));
        model.draws = {{0, glm::mat4(1), "receiver"}, {1, glm::mat4(1), "caster"}};
        viewer::Renderer renderer(model, VIEWER_SHADER_DIR);
        renderer.setNight(true);
        renderer.setHaze(false);
        renderer.setGroundFog(false);
        renderer.resize(width, height);
        renderer.setFlashlightShadows(false);
        renderer.render(camera);
        const float clear = brightness(camera, point);
        renderer.setFlashlightShadows(true);
        renderer.render(camera);
        ratios[sample++] = brightness(camera, point) / clear;
        viewer::Renderer::checkErrors("flashlight range regression");
    }
    require(ratios[0] < .3f && ratios[1] > .5f && ratios[1] < .95f && std::abs(ratios[2] - 1) < .02f,
            "Flashlight shadows must fade between 20 and 25 m and stop beyond 25 m");
}
}

int main(int argc, char** argv) {
    if (!glfwInit()) { std::cout << "SKIP: no display\n"; return 77; }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width, height, "Shadow regression", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        checkFlashlightWall(argc>1 ? argv[1] : "");
        checkScene(false, false);
        checkScene(true, false);
        checkScene(false, true);
        checkScene(false, false, true);
        checkTerrainCaster();
        checkTreeCaster();
        checkObjectPresets(window, argc > 2 && std::string(argv[2]) == "--display-switch");
        checkAnimatedCaster();
        checkMovingSun();
        checkResolutionSwitch();
        checkReversedRoadDepth();
        checkFlashlight(FlashlightCaster::Opaque, false, argc > 1 ? argv[1] : "");
        checkFlashlight(FlashlightCaster::Masked);
        checkFlashlight(FlashlightCaster::Opaque, true);
        checkFlashlight(FlashlightCaster::Blended);
        checkFlashlight(FlashlightCaster::Zombie);
        checkFlashlight(FlashlightCaster::Tree);
        checkFlashlight(FlashlightCaster::Door);
        checkFlashlightRange();
        checkRemoteFlashlights(argc > 1 ? argv[1] : "");
        std::cout << "Shadow rendering tests passed (" << glGetString(GL_RENDERER) << ")\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
