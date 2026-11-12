#include "boid/bird_flock.hpp"
#include "boid/bird_renderer.hpp"
#include "player_attributes.hpp"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
constexpr int size = 256;
using Pixel = std::array<unsigned char, 4>;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// A colored triangle makes opacity/saturation checks independent of the real
// pigeon's subpixel silhouette. All three valid LODs share its visible surface.
struct Asset {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("bird-eyesight-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".json");
    explicit Asset(Pixel color = {200,50,20,255}) {
        std::ofstream file(path);
        file << "{\"schema\":\"godollo.pigeon-flock\",\"version\":1,\"duration\":1,\"frame_count\":2,\"atlas_rgba\":[";
        for (int pixel = 0; pixel < 256; ++pixel)
            file << (pixel ? "," : "") << int(color[0]) << ',' << int(color[1]) << ','
                 << int(color[2]) << ',' << int(color[3]);
        file << "],\"levels\":[";
        for (int level = 0; level < 3; ++level) {
            if (level) file << ',';
            file << "{\"uv\":[[0.5,0.5],[0.5,0.5],[0.5,0.5]],\"indices\":[";
            for (int triangle = 0; triangle < 3 - level; ++triangle)
                file << (triangle ? "," : "") << "0,1,2";
            file << "],\"samples\":[";
            for (int frame = 0; frame < 2; ++frame)
                file << (frame ? "," : "") << "[-1.3,-1.3,0,0,0,1],[1.3,-1.3,0,0,0,1],[0,1.3,0,0,0,1]";
            file << "]}";
        }
        file << "]}";
        require(static_cast<bool>(file), "Cannot create bird eyesight fixture");
    }
    ~Asset() { std::error_code error; std::filesystem::remove(path, error); }
};

struct Target {
    GLuint framebuffer = 0, color = 0, depth = 0;
    Target() {
        glGenFramebuffers(1, &framebuffer); glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glGenTextures(1, &color); glBindTexture(GL_TEXTURE_2D, color);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        glGenRenderbuffers(1, &depth); glBindRenderbuffer(GL_RENDERBUFFER, depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, size, size);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
        require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                "Bird eyesight framebuffer must be complete");
        glViewport(0, 0, size, size);
        glDepthFunc(GL_LESS);
    }
    ~Target() {
        glDeleteFramebuffers(1, &framebuffer); glDeleteTextures(1, &color); glDeleteRenderbuffers(1, &depth);
    }
    void clear(float depthValue = 1) const {
        glDepthMask(GL_TRUE); glClearDepth(depthValue);
        glClearColor(.08f, .2f, .45f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }
    Pixel pixel() const {
        Pixel result{};
        glReadPixels(size/2, size/2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
        return result;
    }
    float centerDepth() const {
        float result = 0;
        glReadPixels(size/2, size/2, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &result);
        return result;
    }
};

std::size_t instances(const viewer::BirdDrawStats& stats) {
    return stats.instances[0] + stats.instances[1] + stats.instances[2];
}

void checkRendering(const Asset& asset) {
    Target target;
    viewer::BirdRenderer renderer(VIEWER_SHADER_DIR, asset.path);
    viewer::Camera camera;
    camera.setPosition({0, 0, 0}); camera.setOrientation(-90, 0);
    viewer::FlockBird bird;
    bird.velocity = {0, 0, 1};
    viewer::PlayerAttributes attributes;
    const auto render = [&](float distance) {
        target.clear(); bird.position = {0, 0, -distance};
        return renderer.draw(camera, 1, 0, {bird});
    };
    render(150);
    const Pixel opaque = target.pixel();
    const float opaqueDepth = target.centerDepth();
    target.clear(); const Pixel background = target.pixel();
    require(opaque != background && opaqueDepth < 1, "Synthetic bird must cover the center pixel");

    renderer.setPlayerAttributes(attributes);
    require(instances(render(150)) == 1, "Half-visible bird must retain its single batched instance");
    const auto half = target.pixel();
    for (std::size_t channel = 0; channel < 3; ++channel)
        require(std::abs(float(half[channel]) - (float(opaque[channel])+float(background[channel]))*.5f) <= 1.5f,
                "Bird at 150 m must blend at 50 percent");
    require(half[3] == background[3] && target.centerDepth() == opaqueDepth,
            "Partly visible birds must preserve scene alpha and write their real depth");
    render(100); const auto full = target.pixel();
    renderer.clearPlayerAttributes(); render(100);
    require(target.pixel() == full, "Birds at the lower threshold must remain fully opaque");
    renderer.setPlayerAttributes(attributes);
    for (const float distance : {200.f, 250.f}) {
        require(instances(render(distance)) == 0, "Birds at or beyond the upper threshold must be culled");
        require(target.pixel() == background && target.centerDepth() == 1,
                "Invisible birds must leave color and depth untouched");
    }
    camera.cycleViewMode();
    require(instances(render(250)) == 1 && target.pixel() != background && target.centerDepth() < 1,
            "Scope magnification must extend bird visibility using projected size");
    camera.cycleViewMode(); camera.cycleViewMode();

    renderer.clearPlayerAttributes(); render(10); const auto original = target.pixel();
    attributes.setEyesight(.25f); renderer.setPlayerAttributes(attributes); render(10);
    const auto desaturated = target.pixel();
    const auto chroma = [](Pixel value) {
        return int(*std::max_element(value.begin(), value.begin()+3)) -
               int(*std::min_element(value.begin(), value.begin()+3));
    };
    require(chroma(desaturated) < chroma(original), "Poor eyesight must reduce bird saturation");
    require(instances(render(50)) == 0 && target.centerDepth() == 1,
            "Quarter eyesight must move the invisible threshold to 50 m");
    attributes.setEyesight(2.f); renderer.setPlayerAttributes(attributes); render(10);
    require(chroma(target.pixel()) > chroma(original), "Above-normal eyesight must increase bird saturation");

    attributes.setEyesight(1.f); renderer.setPlayerAttributes(attributes);
    std::vector<viewer::FlockBird> birds(3, bird);
    birds[0].position = {-2, 0, -5}; birds[1].position = {0, 0, -25}; birds[2].position = {20, 0, -75};
    target.clear();
    const auto batches = renderer.draw(camera, 1, 0, birds);
    require(batches.instances == std::array<std::size_t, 3>{1, 1, 1},
            "Eyesight must retain the three existing projected-size bird batches");
}

void checkState(const Asset& asset) {
    Target target;
    viewer::BirdRenderer renderer(VIEWER_SHADER_DIR, asset.path);
    renderer.setPlayerAttributes(viewer::PlayerAttributes{});
    viewer::Camera camera; camera.setPosition({0, 0, 0}); camera.setOrientation(-90, 0);
    viewer::FlockBird bird; bird.position = {0, 0, -150}; bird.velocity = {0, 0, 1};
    target.clear();
    glBlendFuncSeparate(GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBlendEquationSeparate(GL_FUNC_REVERSE_SUBTRACT, GL_MAX);
    glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); glEnable(GL_CULL_FACE); glDisable(GL_BLEND);
    renderer.draw(camera, 1, 0, {bird});
    const std::array<GLenum, 6> names{GL_BLEND_SRC_RGB, GL_BLEND_DST_RGB, GL_BLEND_SRC_ALPHA,
        GL_BLEND_DST_ALPHA, GL_BLEND_EQUATION_RGB, GL_BLEND_EQUATION_ALPHA};
    const std::array<GLint, 6> expected{GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR, GL_SRC_ALPHA,
        GL_ONE_MINUS_SRC_ALPHA, GL_FUNC_REVERSE_SUBTRACT, GL_MAX};
    for (std::size_t i = 0; i < names.size(); ++i) {
        GLint value = 0; glGetIntegerv(names[i], &value);
        require(value == expected[i], "Bird eyesight must restore all blend factors/equations");
    }
    GLboolean write = GL_TRUE; glGetBooleanv(GL_DEPTH_WRITEMASK, &write);
    require(!glIsEnabled(GL_DEPTH_TEST) && !write && !glIsEnabled(GL_BLEND) && glIsEnabled(GL_CULL_FACE),
            "Bird eyesight must restore depth, blending, and culling enables");
    glDepthMask(GL_TRUE);
    require(glGetError() == GL_NO_ERROR, "OpenGL error in bird eyesight state check");
}

void checkFog(const Asset& asset) {
    // Neutral surface and fog isolate the fog contribution from the existing
    // eyesight saturation rule. At 20 m even quarter eyesight is fully opaque.
    Target target;
    viewer::BirdRenderer renderer(VIEWER_SHADER_DIR, asset.path);
    viewer::Camera camera; camera.setPosition({0,0,0}); camera.setOrientation(-90,0);
    viewer::FlockBird bird; bird.position = {0,0,-20}; bird.velocity = {0,0,1};
    const auto render = [&](const viewer::Atmosphere* atmosphere) {
        target.clear();
        const auto stats = renderer.draw(camera,1,0,{bird},glm::vec3(1),atmosphere);
        require(instances(stats) == 1 && target.centerDepth() < 1,
                "Fog must retain the bird's batch and scene depth");
        return target.pixel();
    };
    const auto clear = render(nullptr);
    const auto linear = [](float color) {
        return color <= .04045f ? color / 12.92f : std::pow((color + .055f) / 1.055f,2.4f);
    };
    const auto srgb = [](float color) {
        return color <= .0031308f ? 12.92f * color : 1.055f * std::pow(color,1.f/2.4f) - .055f;
    };
    viewer::Atmosphere atmosphere;
    atmosphere.color = glm::vec3(.65f);
    atmosphere.startDistance = 0;
    atmosphere.groundFog.baseHeight = 1;
    atmosphere.groundFog.height = 8;
    atmosphere.groundFog.startDistance = 0;
    const float halfDepth = std::log(2.f) / 20.f;
    const auto expect = [&](const Pixel& pixel, float fogContribution) {
        for (std::size_t channel = 0; channel < 3; ++channel) {
            const float base = linear(clear[channel] / 255.f);
            const float expected = srgb(base + (.65f - base) * fogContribution) * 255.f;
            require(std::abs(float(pixel[channel]) - expected) <= 2.f,
                    "Bird haze/ground-fog contribution must scale linearly with player eyesight");
        }
        require(pixel[3] == 255, "Fog must preserve opaque bird alpha");
    };
    for (int source = 0; source < 3; ++source) {
        // Haze alone, a horizontal ray below the ground layer, then both.
        // Each case has total optical depth ln(2), giving 50 percent fog.
        atmosphere.density = source == 0 ? halfDepth : source == 2 ? halfDepth * .5f : 0;
        atmosphere.groundFog.density = source == 1 ? halfDepth : source == 2 ? halfDepth * .5f : 0;
        renderer.clearPlayerAttributes();
        expect(render(&atmosphere),.5f);
        for (int view = 0; view < 3; ++view) {
            for (const auto& setting : {std::pair<float,float>{.25f,1}, {.5f,1}, {1,1}, {1.5f,.75f}, {2,.5f}}) {
                viewer::PlayerAttributes attributes; attributes.setEyesight(setting.first);
                renderer.setPlayerAttributes(attributes);
                expect(render(&atmosphere),.5f * setting.second);
            }
            camera.cycleViewMode();
        }
    }
    renderer.clearPlayerAttributes();
    require(render(nullptr) == clear,
            "Omitting the atmosphere after a fogged draw must restore the exact fog-free preview");
    atmosphere.density = 0;
    atmosphere.groundFog.density = halfDepth;
    camera.setPosition({0,20,0}); bird.position.y = 20;
    require(render(&atmosphere) == clear, "Birds entirely above the ground-fog layer must stay clear");
    camera.setPosition({0,0,0}); bird.position.y = 0;
    atmosphere.startDistance = atmosphere.groundFog.startDistance = 30;
    atmosphere.density = halfDepth;
    require(render(&atmosphere) == clear, "Birds inside both fog clear distances must stay clear");
}
} // namespace

int main() {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(size, size, "Bird eyesight regression", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); viewer::initializeOpenGL();
    int result = 0;
    try {
        Asset asset; checkRendering(asset); checkState(asset);
        Asset neutral({96,96,96,255}); checkFog(neutral);
        std::cout << "Bird eyesight opacity/saturation/fog/scope/depth/batching checks passed ("
                  << glGetString(GL_RENDERER) << ")\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
