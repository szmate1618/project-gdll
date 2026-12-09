#include "renderer.hpp"
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
constexpr int width = 1280, height = 720;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

viewer::Primitive plane(float left, float right, int material) {
    viewer::Primitive result;
    result.material = material;
    result.vertices = {
        {{left,0,-6},{0,1,0},{0,0}}, {{right,0,-6},{0,1,0},{1,0}},
        {{right,0,6},{0,1,0},{1,1}}, {{left,0,6},{0,1,0},{0,1}}};
    result.indices = {0,2,1,0,3,2};
    return result;
}

viewer::Model scene() {
    viewer::Model model;
    // Adjacent swatches in the original terrain texture: lush, sparse, red,
    // neutral and blue. The last green panel is a separate, non-terrain prop.
    model.images.push_back({5,1,{70,95,45,255, 91,95,70,255, 125,60,50,255,
                                 95,95,95,255, 50,65,100,255}});
    model.textures.push_back({0});
    viewer::Material terrain;
    terrain.baseColorTexture = 0;
    model.materials.push_back(terrain);
    viewer::Material prop;
    prop.baseColor = {.06f,.14f,.04f,1};
    model.materials.push_back(prop);
    model.primitives = {plane(-12,8,0), plane(8,12,1)};
    model.draws = {{0,glm::mat4(1),"terrain"}, {1,glm::mat4(1),"green_prop"}};
    // Cover several terrain chunks so the daylight draw, full lighting
    // fallback and subsequent ordinary prop all exercise the map paths.
    for (auto& vertex : model.primitives.front().vertices) vertex.position.z *= 25;
    model.boundsMin = {-12,0,-150}; model.boundsMax = {12,0,150};
    return model;
}

std::vector<unsigned char> capture(viewer::Renderer& renderer, const viewer::Camera& camera, bool detail) {
    renderer.setTerrainGrass(detail);
    renderer.render(camera);
    std::vector<unsigned char> pixels(width * height * 3);
    glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
    return pixels;
}

double difference(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b,
                  const viewer::Camera& camera, float worldX) {
    const auto center = glm::project(glm::vec3(worldX,0,0),camera.view(),
        camera.projection(float(width)/height),glm::vec4(0,0,width,height));
    double sum = 0;
    for (int y = int(center.y)-16; y < int(center.y)+16; ++y)
        for (int x = int(center.x)-16; x < int(center.x)+16; ++x)
            for (int channel = 0; channel < 3; ++channel) {
                const auto i = static_cast<std::size_t>((y*width+x)*3+channel);
                sum += std::abs(int(a[i])-int(b[i]));
            }
    return sum / (32*32*3);
}

void check(const std::filesystem::path& output) {
    viewer::Renderer renderer(scene(),VIEWER_SHADER_DIR);
    renderer.resize(width,height);
    renderer.setHaze(false); renderer.setGroundFog(false); renderer.setShadows(false);
    viewer::SunLighting lighting;
    lighting.color = {0,0,0}; lighting.skyAmbient = lighting.groundAmbient = {1,1,1};
    renderer.setLighting(lighting);
    viewer::Camera camera;
    camera.setPosition({0,14,0}); camera.setOrientation(-90,-89);
    const auto off = capture(renderer,camera,false);
    if (!output.empty()) renderer.writeScreenshot(output / "swatches-off.ppm");
    const auto on = capture(renderer,camera,true);
    if (!output.empty()) renderer.writeScreenshot(output / "swatches-on.ppm");
    const auto green = difference(off,on,camera,-10), sparse = difference(off,on,camera,-6);
    require(green > .5, "Green terrain must gain visible grass detail");
    require(sparse > 0 && sparse < green * .7, "Sparse grass must fade smoothly with weaker green dominance");
    for (float x : {-2.f,2.f,6.f,10.f})
        require(difference(off,on,camera,x) == 0, "Red, neutral, blue terrain and green props must remain unchanged");
    renderer.setExplosionLights({{{-10,1,0}, glm::vec3(1), 3}});
    const auto lit = capture(renderer,camera,true);
    require(difference(on,lit,camera,-10) > 1, "A daytime point light must illuminate nearby grass");
    require(difference(on,lit,camera,-6) == 0, "Grass outside the light must keep its detail");
    renderer.setExplosionLights({});
    require(on == capture(renderer,camera,true), "Grass must return to daylight when the point light ends");
    require(off == capture(renderer,camera,false), "Disabling grass must restore the original terrain exactly");
    camera.setPosition({0,80,0});
    require(capture(renderer,camera,false) == capture(renderer,camera,true), "Distant terrain must retain the original color");
    viewer::Renderer::checkErrors("terrain grass coverage and draw state");
    std::cout << "Grass coverage: green difference=" << green << ", sparse=" << sparse << '\n';
}
} // namespace

int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width,height,"Terrain grass regression",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); viewer::initializeOpenGL();
    int result = 0;
    try {
        const std::filesystem::path output = argc > 1 ? argv[1] : "";
        if (!output.empty()) std::filesystem::create_directories(output);
        check(output);
        std::cout << "Terrain grass tests passed (" << glGetString(GL_RENDERER) << ")\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
