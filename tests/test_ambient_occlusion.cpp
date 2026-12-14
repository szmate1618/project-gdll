#include "renderer.hpp"

#include <GLFW/glfw3.h>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace viewer;
constexpr int width = 641, height = 361;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Model corner() {
    Model model;
    Material gray;
    gray.baseColor = {.65f, .65f, .65f, 1};
    gray.doubleSided = gray.unlit = true;
    model.materials.push_back(gray);
    Primitive mesh;
    mesh.material = 0;
    mesh.vertices = {
        {{-8, 0, 4}, {0, 1, 0}}, {{8, 0, 4}, {0, 1, 0}},
        {{8, 0, -3}, {0, 1, 0}}, {{-8, 0, -3}, {0, 1, 0}},
        {{-8, 0, -3}, {0, 0, 1}}, {{8, 0, -3}, {0, 0, 1}},
        {{8, 3, -3}, {0, 0, 1}}, {{-8, 3, -3}, {0, 0, 1}}
    };
    mesh.indices = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
    model.primitives.push_back(mesh);
    model.draws.push_back({0, glm::mat4(1), "corner"});
    return model;
}

struct Frame {
    GLuint primitives;
    GLint depthType;
    std::vector<unsigned char> color;
    std::vector<float> depth;
};

Frame draw(Renderer& renderer, const Camera& camera) {
    Frame frame;
    GLuint query;
    glGenQueries(1, &query);
    glBeginQuery(GL_PRIMITIVES_GENERATED, query);
    renderer.render(camera);
    glEndQuery(GL_PRIMITIVES_GENERATED);
    glGetQueryObjectuiv(query, GL_QUERY_RESULT, &frame.primitives);
    glDeleteQueries(1, &query);
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
        GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &frame.depthType);
    frame.color.resize(width * height * 4);
    frame.depth.resize(width * height);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, frame.color.data());
    glReadPixels(0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, frame.depth.data());
    Renderer::checkErrors("ambient occlusion readback");
    return frame;
}

void check(GLFWwindow* window) {
    const auto model = corner();
    Renderer renderer(model, VIEWER_SHADER_DIR);
    renderer.setShadowCasters(ShadowCasters::None);
    renderer.setHaze(false);
    renderer.setGroundFog(false);
    Camera camera;
    camera.setPosition({0, 1.6f, 3});
    camera.setOrientation(-90, -15);
    require(!renderer.ambientOcclusionEnabled(), "Ambient occlusion must default off");
    renderer.setAmbientOcclusion(true);
    RuntimeGraphicsSettings graphics(window, renderer, model, false);
    require(graphics.settings().ambientOcclusion, "Graphics must reflect a saved startup preference");
    renderer.resize(640, 360);
    renderer.render(camera);
    renderer.resize(width, height);
    auto settings = graphics.settings();
    for (auto mode : {SceneDepthMode::Conventional24, SceneDepthMode::Conventional32, SceneDepthMode::Reversed32}) {
        if (mode == SceneDepthMode::Reversed32 && !renderer.reversedDepthSupported()) continue;
        renderer.setSceneDepthMode(mode);
        const auto shaded = draw(renderer, camera);
        require(draw(renderer, camera).color == shaded.color, "A stationary view must have stable contact shading");
        Camera moved = camera;
        moved.setOrientation(-90, -3);
        require(draw(renderer, moved).color != shaded.color, "The contact shadow must move with the corner");
        require(draw(renderer, camera).color == shaded.color, "Contact shading must be independent of prior views");
        GLint texture;
        glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
            GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &texture);
        settings.ambientOcclusion = false;
        graphics.apply(settings);
        require(!glIsTexture(texture), "Disabling must release the sampleable depth texture");
        const auto plain = draw(renderer, camera);
        require(plain.depthType == GL_RENDERBUFFER && shaded.depthType == GL_TEXTURE,
                "Disabling must restore ordinary scene depth storage");
        require(shaded.primitives == plain.primitives + 2, "Only enabled frames should draw both fullscreen triangles");
        require(plain.depth == shaded.depth, "Ambient occlusion must preserve opaque scene depth");
        int contacts = 0;
        for (int i = 0; i < width * height; ++i) {
            const int y = i / width;
            const int change = int(plain.color[4*i]) - shaded.color[4*i];
            require(plain.color[4*i + 3] == shaded.color[4*i + 3], "Ambient occlusion must preserve alpha");
            require(change >= 0, "Occlusion must never brighten a surface");
            if (std::abs(y - height / 2) < 12 && change > 8) ++contacts;
            if (y < 60 || y > height - 90) require(change <= 1, "Flat surfaces and sky must remain clear");
        }
        require(contacts > width, "The wall and floor junction must receive contact shading");
        settings.ambientOcclusion = true;
        graphics.apply(settings);
        require(draw(renderer, camera).color == shaded.color, "Enabling again must reproduce the same shading");
    }
    camera.setPosition({0, 1.6f, 41});
    camera.setOrientation(-90, -2);
    const auto distant = draw(renderer, camera);
    renderer.setAmbientOcclusion(false);
    require(draw(renderer, camera).color == distant.color, "Surfaces beyond 35 m must be unchanged");
}
} // namespace

int main() {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(width, height, "Ambient occlusion", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int status = 0;
    try {
        viewer::initializeOpenGL();
        check(window);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        status = 1;
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    return status;
}
