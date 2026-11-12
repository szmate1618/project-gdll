#include "renderer.hpp"

#include <GLFW/glfw3.h>

#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using Pixel = std::array<unsigned char, 4>;
constexpr Pixel white{255,255,255,255}, black{0,0,0,255};

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::vector<Pixel> pixels(int width, int height) {
    std::vector<Pixel> result(static_cast<std::size_t>(width) * height);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,result.data());
    return result;
}

const Pixel& at(const std::vector<Pixel>& image, int width, int x, int y) {
    return image[static_cast<std::size_t>(y) * width + x];
}

void clearScene(viewer::Renderer& renderer) {
    renderer.render(viewer::Camera{});
    glClearColor(1,1,1,1);
    glClear(GL_COLOR_BUFFER_BIT);
}

void checkShapeAndScaling(int width, int height, const std::filesystem::path& output) {
    viewer::Renderer renderer(viewer::Model{},VIEWER_SHADER_DIR);
    renderer.setShadows(false);
    renderer.resize(width,height);
    for (const float loss : {0.f,.249f,.25f}) {
        clearScene(renderer);
        renderer.applyTunnelVision(loss);
        const auto clear = pixels(width,height);
        for (const auto& color : clear)
            require(color == white, "Blood loss through 25 percent must leave every scene pixel unchanged");
    }

    clearScene(renderer);
    renderer.applyTunnelVision(1.f);
    const auto full = pixels(width,height);
    require(at(full,width,width/2,height/2) == white &&
            at(full,width,width/4,height/2) == white &&
            at(full,width,width/2,height/4) == white,
            "The central oval must remain fully visible at maximum blood loss");
    require(at(full,width,0,0) == black && at(full,width,width-1,height-1) == black,
            "Maximum tunnel vision must reach black at the scene corners");
    require(at(full,width,0,height/2)[0] <= 1 && at(full,width,width/2,0)[0] <= 1,
            "The opaque perimeter must reach all four screen edges");
    const auto gradient = at(full,width,width*7/8,height/2)[0];
    require(gradient > 10 && gradient < 245,
            "Outside the clear oval there must be a visible gradient into black");
    std::size_t clearCount = 0;
    for (const auto& color : full) {
        if (color == white) ++clearCount;
        require(color[0] == color[1] && color[1] == color[2] && color[3] == 255,
                "Tunnel vision must darken neutrally and preserve destination alpha");
    }
    // Byte quantization adds a thin near-white band outside the actual clear
    // oval; tolerate it while catching a quarter-width or quarter-radius mask.
    const float clearArea = float(clearCount) / float(full.size());
    require(clearArea > .24f && clearArea < .275f,
            "At maximum blood loss the fully visible central oval must occupy about one quarter of the screen");

    float previousArea = 1.1f;
    for (const float loss : {.25f,.30f,.40f,.50f,.625f,.75f,.875f,1.f}) {
        clearScene(renderer);
        renderer.applyTunnelVision(loss);
        const auto image = pixels(width,height);
        std::size_t visible = 0;
        for (const auto& color : image) if (color == white) ++visible;
        const float area = float(visible) / float(image.size());
        // The rule is linear in visible area, including the broad early ovals
        // clipped by the screen edges. Allow the byte-quantized near-white rim.
        require(std::abs(area - (1.25f - loss)) < .02f,
                "The fully visible screen area must shrink linearly from all at 25 percent blood loss to one quarter at 100");
        require(area < previousArea,
                "Increasing blood loss must progressively shrink the clear central region");
        previousArea = area;
        require(at(image,width,width/2,height/2) == white,
                "The center must remain fully visible throughout the blood-loss range");
        const auto side = at(image,width,width*19/20,height/2)[0];
        if (loss == .5f)
            require(side == 255, "Moderate blood loss must preserve the wider clear oval");
        if (loss == .75f)
            require(side < 245, "Severe blood loss must move previously clear pixels into the dark gradient");
    }

    if (!output.empty()) {
        for (const int loss : {25,50,75,100}) {
            clearScene(renderer);
            renderer.applyTunnelVision(float(loss)/100.f);
            renderer.writeScreenshot(output / (std::to_string(width) + "x" + std::to_string(height) +
                                     "-blood-loss-" + std::to_string(loss) + ".ppm"));
        }
    }

    clearScene(renderer);
    renderer.applyTunnelVision(1.f);
    renderer.beginOverlay(width*2,height*2);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0,0,2,2);
    glClearColor(0,1,0,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    const auto composed = pixels(width*2,height*2);
    require(at(composed,width*2,0,0) == Pixel{0,255,0,255},
            "HUD pixels drawn after tunnel vision must remain visible at native resolution");
    require(at(composed,width*2,3,3) == black,
            "Composing the HUD must retain the scene's tunnel vision underneath");
}

void checkState() {
    viewer::Renderer renderer(viewer::Model{},VIEWER_SHADER_DIR);
    renderer.setShadows(false);
    renderer.resize(160,90);
    clearScene(renderer);
    GLuint vao = 0;
    glGenVertexArrays(1,&vao);
    glBindVertexArray(vao);
    glUseProgram(0);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_GREATER); glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE); glCullFace(GL_FRONT); glFrontFace(GL_CW);
    glEnable(GL_SCISSOR_TEST); glScissor(1,2,3,4);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_DST_COLOR,GL_ONE_MINUS_DST_COLOR,GL_DST_ALPHA,GL_ONE_MINUS_DST_ALPHA);
    glBlendEquationSeparate(GL_FUNC_REVERSE_SUBTRACT,GL_MAX);

    const std::array<GLenum, 13> names{GL_CURRENT_PROGRAM,GL_VERTEX_ARRAY_BINDING,
        GL_DRAW_FRAMEBUFFER_BINDING,GL_READ_FRAMEBUFFER_BINDING,GL_DEPTH_FUNC,
        GL_CULL_FACE_MODE,GL_FRONT_FACE,GL_BLEND_SRC_RGB,GL_BLEND_DST_RGB,
        GL_BLEND_SRC_ALPHA,GL_BLEND_DST_ALPHA,GL_BLEND_EQUATION_RGB,GL_BLEND_EQUATION_ALPHA};
    std::array<GLint,names.size()> before{};
    for (std::size_t index = 0; index < names.size(); ++index)
        glGetIntegerv(names[index],&before[index]);
    GLint viewport[4]{}; glGetIntegerv(GL_VIEWPORT,viewport);

    renderer.applyTunnelVision(1.f);
    for (std::size_t index = 0; index < names.size(); ++index) {
        GLint after = 0; glGetIntegerv(names[index],&after);
        require(after == before[index], "Tunnel vision must restore program, VAO, framebuffer and drawing state");
    }
    GLint afterViewport[4]{}; glGetIntegerv(GL_VIEWPORT,afterViewport);
    for (int index = 0; index < 4; ++index)
        require(afterViewport[index] == viewport[index], "Tunnel vision must preserve the scene viewport");
    GLboolean write = GL_FALSE; glGetBooleanv(GL_DEPTH_WRITEMASK,&write);
    require(write && glIsEnabled(GL_DEPTH_TEST) && glIsEnabled(GL_CULL_FACE) &&
            glIsEnabled(GL_SCISSOR_TEST) && glIsEnabled(GL_BLEND),
            "Tunnel vision must restore depth writes and depth/cull/scissor/blend enables");
    const auto image = pixels(160,90);
    require(at(image,160,0,0) == black && at(image,160,80,45) == white,
            "Incoming depth, culling, scissor and blend state must not obstruct the effect");

    glDisable(GL_SCISSOR_TEST); glDisable(GL_CULL_FACE); glDisable(GL_BLEND);
    glDepthFunc(GL_LESS); glFrontFace(GL_CCW);
    glBlendEquationSeparate(GL_FUNC_ADD,GL_FUNC_ADD);
    glBindVertexArray(0); glDeleteVertexArrays(1,&vao);
    viewer::Renderer::checkErrors("tunnel vision state restoration");
}
} // namespace

int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(640,480,"Tunnel vision regression",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); viewer::initializeOpenGL();
    int result = 0;
    try {
        const std::filesystem::path output = argc > 1 ? argv[1] : "";
        checkShapeAndScaling(320,180,output);
        checkShapeAndScaling(180,320,output);
        checkState();
        std::cout << "Tunnel vision threshold, clear area, gradient, linear area scaling, HUD and GL state checks passed ("
                  << glGetString(GL_RENDERER) << ")\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
