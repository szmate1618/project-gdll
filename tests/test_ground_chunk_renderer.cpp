#include "renderer.hpp"

#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <array>
#include <iostream>
#include <stdexcept>

namespace {
constexpr int width = 320, height = 240;
const glm::vec3 offset{640, 0, -384};

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void triangle(viewer::Primitive& mesh, std::array<glm::vec3, 3> points, glm::vec3 color) {
    for (const auto point : points) {
        viewer::Vertex vertex;
        vertex.position = point;
        vertex.normal = {0, 1, 0};
        vertex.color = glm::vec4(color, 1);
        mesh.indices.push_back(static_cast<std::uint32_t>(mesh.vertices.size()));
        mesh.vertices.push_back(vertex);
    }
}

viewer::Model fixture(const char* name) {
    viewer::Model model;
    model.materials.emplace_back();
    model.materials.back().doubleSided = true;
    auto& mesh = model.primitives.emplace_back();
    mesh.material = 0;
    triangle(mesh, {{{-12,0,-15}, {-12,0,4}, {16,0,4}}}, {1,1,1});
    triangle(mesh, {{{-12,0,-15}, {16,0,4}, {16,0,-15}}}, {1,1,1});
    // The red and blue triangles overlap. Their centroids lie in opposite
    // cells outside the camera. The first triangle wins the depth tie.
    triangle(mesh, {{{-2,2,-15}, {-2,2,-2}, {440,2,-7}}}, {1,0,0});
    for (int i = 0; i < 64; ++i) {
        const float x = 1600.f + 16.f * i;
        triangle(mesh, {{{x,0,250}, {x,0,260}, {x+10,0,250}}}, {1,1,1});
    }
    triangle(mesh, {{{-440,2,-7}, {10,2,-2}, {10,2,-15}}}, {0,0,1});
    // Behind the camera in a separate cell, casting onto the foreground.
    triangle(mesh, {{{1,3,7}, {5,3,7}, {5,5,7}}}, {1,1,1});
    triangle(mesh, {{{1,3,7}, {5,5,7}, {1,5,7}}}, {1,1,1});
    model.draws.push_back({0, glm::translate(glm::mat4(1), offset), name});
    auto& draw = model.draws.back();
    draw.fence = draw.name == "fence_panels";
    draw.terrainOverlay = draw.name == "fitted_path";
    return model;
}

struct Frame { GLuint triangles; std::vector<unsigned char> pixels; };

Frame render(viewer::Renderer& renderer, const viewer::Camera& camera, bool shadows) {
    renderer.setShadows(shadows);
    GLuint query;
    glGenQueries(1, &query);
    glBeginQuery(GL_PRIMITIVES_GENERATED, query);
    renderer.render(camera);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    Frame frame;
    glGetQueryObjectuiv(query, GL_QUERY_RESULT, &frame.triangles);
    glDeleteQueries(1, &query);
    frame.pixels.resize(width * height * 3);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, frame.pixels.data());
    return frame;
}

void check(const char* name, viewer::SceneDepthMode mode) {
    viewer::Renderer direct(fixture("unpartitioned_reference"), VIEWER_SHADER_DIR);
    viewer::Renderer chunked(fixture(name), VIEWER_SHADER_DIR);
    if (mode == viewer::SceneDepthMode::Reversed32 && !direct.reversedDepthSupported()) return;
    viewer::SunLighting sun;
    sun.direction = {0,1,1};
    for (auto* renderer : {&direct, &chunked}) {
        renderer->resize(width, height);
        renderer->setSceneDepthMode(mode);
        renderer->setLighting(sun);
        renderer->setTerrainGrass(false);
        renderer->setGroundFog(false);
        renderer->setHaze(false);
    }
    viewer::Camera camera;
    camera.setPosition(offset + glm::vec3(4,8,6));
    camera.setOrientation(-90,-57.5f);
    const viewer::Frustum frustum(camera.projection(float(width) / height) * camera.view());
    require(!frustum.intersects(offset + glm::vec3(1,3,7), offset + glm::vec3(5,5,7)),
            "Shadow caster should lie outside the camera");
    const auto fullColor = render(direct, camera, false);
    const auto fullShadows = render(direct, camera, true);
    require(fullColor.pixels != fullShadows.pixels, "Fixture must cast visible shadows");
    const auto color = render(chunked, camera, false);
    const auto shadows = render(chunked, camera, true);
    require(color.pixels == fullColor.pixels, "Camera culling lost crossing triangles or changed coplanar order");
    require(shadows.pixels == fullShadows.pixels, "Sun culling changed visible shadows");
    require(color.triangles + 64 <= fullColor.triangles, "Camera should skip distant triangles");
    require(shadows.triangles - color.triangles + 64 <= fullShadows.triangles - fullColor.triangles,
            "Sun should skip triangles outside its light volume");
    chunked.setSceneCulling(false);
    const auto cameraDisabled = render(chunked, camera, true);
    require(cameraDisabled.triangles == fullColor.triangles + shadows.triangles - color.triangles &&
            cameraDisabled.pixels == fullShadows.pixels, "Disabling camera culling must leave sun culling independent");

    // Both camera passes now draw the whole mesh. Only the flashlight can
    // account for a difference in the number of submitted triangles.
    for (auto* renderer : {&direct, &chunked}) {
        renderer->setNight(true);
        renderer->setFlashlight(true);
        renderer->setFlashlightShadows(true);
    }
    const auto fullBeam = render(direct, camera, true);
    const auto beam = render(chunked, camera, true);
    require(beam.triangles > fullColor.triangles && beam.triangles + 64 <= fullBeam.triangles,
            "Flashlight must retain nearby geometry and skip distant cells independently of camera culling");
    require(beam.pixels == fullBeam.pixels, "Flashlight culling changed visible shadows");
    viewer::Renderer::checkErrors("ground chunk culling");
}
}

int main() {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width, height, "Ground chunks", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    viewer::initializeOpenGL();
    int result = 0;
    try {
        for (const auto* name : {"terrain", "roads_asphalt", "railways_ballast", "fence_panels", "fitted_path"})
            for (const auto mode : {viewer::SceneDepthMode::Conventional24, viewer::SceneDepthMode::Reversed32})
                check(name, mode);
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
