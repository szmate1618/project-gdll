#include "renderer.hpp"

#include <GLFW/glfw3.h>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
constexpr int width = 640, height = 360;
using Image = std::vector<unsigned char>;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Image pixels() {
    Image result(width * height * 3);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, result.data());
    return result;
}

glm::vec3 sample(const Image& image, int x = width/2, int y = height/2) {
    const auto i = static_cast<std::size_t>((y * width + x) * 3);
    return {image[i], image[i+1], image[i+2]};
}

void checkSky(viewer::SceneDepthMode mode) {
    viewer::Renderer renderer(viewer::Model{}, VIEWER_SHADER_DIR);
    renderer.setSceneDepthMode(mode);
    renderer.setShadows(false);
    renderer.resize(width, height);
    viewer::Camera camera;
    camera.setOrientation(-90, 0);
    renderer.setDayNightLighting(viewer::dayNightLighting(12));
    renderer.render(camera);
    const auto clear = pixels();
    renderer.setSky(true);
    renderer.render(camera);
    const auto day = pixels();
    const auto high = sample(day, width/2, height-1);
    require(sample(day, 0, 0) == sample(clear) && glm::length(sample(day) - sample(clear)) < 2,
            "Sky must meet the existing fog color at and below the horizon");
    require(high.b > high.r + 50 && high.r < sample(day).r - 40,
            "The daylight sky must deepen to blue above the horizon");

    for (const double hour : {6.7, 17.3, 0.0}) {
        const auto lighting = viewer::dayNightLighting(hour);
        renderer.setDayNightLighting(lighting);
        const auto light = hour == 0 ? -lighting.sun.direction : lighting.sun.direction;
        camera = camera.aimed(light);
        renderer.render(camera);
        const auto image = pixels();
        const auto disc = sample(image);
        require(disc.r > 205 && disc.g > 180 && disc.b > 110,
                "The moving sun and opposite moon must project at the center when aimed at them");
        require(glm::length(disc - sample(image, width/2+45)) > 40, "Disc must stand out from its halo");
    }

    camera.setOrientation(-90, 35);
    renderer.setNight(true);
    renderer.render(camera);
    const auto night = pixels();
    int stars = 0;
    for (std::size_t i = 0; i < night.size(); i += 3)
        if (night[i+2] > 45) ++stars;
    require(stars > 50 && stars < 2000, "A clear night must show sparse stars away from the moon");
    camera.setPosition({3500, 180, -2400});
    renderer.render(camera, 4);
    require(pixels() == night, "The sky must stay fixed when the camera moves without rotating");
    float depth = -1;
    glReadPixels(width/2, height/2, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
    require(depth == (mode == viewer::SceneDepthMode::Reversed32 ? 0.f : 1.f),
            "Sky and stars must leave the depth buffer clear");
    renderer.setRain(true);
    auto lightning = viewer::dayNightLighting(0);
    renderer.setDayNightLighting(lightning);
    renderer.render(camera, 8);
    const auto rainy = pixels();
    viewer::applyRainLightning(lightning, 8);
    renderer.setDayNightLighting(lightning);
    renderer.render(camera, 8);
    require(sample(pixels()).b > sample(rainy).b + 60, "Lightning must brighten the rainy sky");
    renderer.setRain(false);
    renderer.setSky(false);
    renderer.setDayNightLighting(viewer::dayNightLighting(12));
    renderer.render(camera);
    require(pixels() == clear, "Disabling the sky must restore the flat background");
    viewer::Renderer::checkErrors("sky, stars and lightning");
}
} // namespace

int main() {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width, height, "Sky regression", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        viewer::initializeOpenGL();
        checkSky(viewer::SceneDepthMode::Conventional24);
        if (viewer::sceneClipControl()) checkSky(viewer::SceneDepthMode::Reversed32);
        std::cout << "Sky rendering tests passed (" << glGetString(GL_RENDERER) << ")\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
