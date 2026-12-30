#include "reticle_overlay.hpp"
#include "weapon_accuracy.hpp"
#include <GLFW/glfw3.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::vector<unsigned char> render(viewer::ReticleOverlay& reticle, viewer::Camera::ViewMode mode,
                                  int width, int height, float radius, glm::vec2 center = {}) {
    glViewport(0, 0, width, height);
    glClearColor(.08f, .10f, .12f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glEnable(GL_CULL_FACE);
    reticle.draw(mode, width, height, radius, center);
    require(!glIsEnabled(GL_DEPTH_TEST) && !glIsEnabled(GL_BLEND) && glIsEnabled(GL_CULL_FACE),
            "Reticle expansion must preserve caller GL state");
    std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 3);
    glReadBuffer(GL_BACK); glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    require(glGetError() == GL_NO_ERROR, "Reticle rendering produced a GL error");
    return pixels;
}
int gap(const std::vector<unsigned char>& pixels, int width, int height, bool horizontal) {
    for (int offset = 0; offset < height / 2; ++offset) {
        const int x = width / 2 + (horizontal ? offset : 0);
        const int y = height / 2 + (horizontal ? 0 : offset);
        if (pixels[(static_cast<std::size_t>(y) * width + x) * 3] > 110) return offset;
    }
    throw std::runtime_error("Expanded crosshair disappeared from the framebuffer");
}
void save(const std::filesystem::path& path, const std::vector<unsigned char>& pixels, int width, int height) {
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << width << ' ' << height << "\n255\n";
    for (int y = height - 1; y >= 0; --y)
        out.write(reinterpret_cast<const char*>(pixels.data() + static_cast<std::size_t>(y) * width * 3), width * 3);
    require(bool(out), "Could not save crosshair capture");
}
} // namespace
int main(int argc, char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    auto* window = glfwCreateWindow(1280, 720, "reticle check", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int result = 0;
    try {
        viewer::initializeOpenGL();
        std::cout << "OpenGL renderer: " << glGetString(GL_RENDERER) << '\n';
        viewer::ReticleOverlay reticle(VIEWER_SHADER_DIR);
        require(argc == 2, "Expected capture directory");
        std::filesystem::create_directories(argv[1]);
        for (const auto size : {glm::ivec2(640, 480), glm::ivec2(1280, 720)}) {
            int previous = -1;
            for (const float sigma : {0.f, .5f, 1.f, 2.f}) {
                const float radius = viewer::inaccuracyCrosshairRadius(sigma, 1.7320508f);
                const auto pixels = render(reticle, viewer::Camera::ViewMode::original, size.x, size.y, radius);
                reticle.setClipping(true);
                glScissor(7, 11, 37, 45);
                require(render(reticle, viewer::Camera::ViewMode::original, size.x, size.y, radius) == pixels,
                        "Clipping changed the normal overlay");
                GLint box[4];
                glGetIntegerv(GL_SCISSOR_BOX, box);
                require(!glIsEnabled(GL_SCISSOR_TEST) && box[0]==7 && box[1]==11 && box[2]==37 && box[3]==45,
                        "Overlay clipping leaked scissor state");
                reticle.setClipping(false);
                const int horizontal = gap(pixels, size.x, size.y, true), vertical = gap(pixels, size.x, size.y, false);
                require(horizontal > previous && std::abs(horizontal - vertical) <= 2,
                        "Crosshair gap must expand monotonically and equally on both axes at different aspects");
                previous = horizontal;
                save(std::filesystem::path(argv[1]) / (std::to_string(size.x) + "-sigma-" + std::to_string(sigma) + ".ppm"),
                     pixels, size.x, size.y);
            }
            const glm::vec2 offset(.12f,-.08f);
            const auto shifted=render(reticle,viewer::Camera::ViewMode::original,size.x,size.y,.006f,offset);
            reticle.setClipping(true);
            require(render(reticle,viewer::Camera::ViewMode::original,size.x,size.y,.006f,offset)==shifted,
                    "Moving crosshair was clipped at its original screen center");
            glm::vec2 sum(0);
            int count=0;
            for (int y=0;y<size.y;y++) for (int x=0;x<size.x;x++)
                if (shifted[3*(x+size.x*y)]>110) { sum+=glm::vec2(x+.5f,y+.5f); ++count; }
            require(count>0 && glm::distance((2.f*sum/float(count)-glm::vec2(size))/float(size.y),offset)<.003f,
                    "Moving crosshair center must project equally on both axes at every aspect ratio");
            reticle.setClipping(false);
            for (const auto mode : {viewer::Camera::ViewMode::zoom10, viewer::Camera::ViewMode::zoom1}) {
                const auto full = render(reticle, mode, size.x, size.y, 0);
                reticle.setClipping(true);
                require(full == render(reticle, mode, size.x, size.y, .3f,offset),
                        "Hip-fire expansion must not change the scoped reticle");
                reticle.setClipping(false);
            }
        }
        const auto offsetOverlay = [&](bool clip, bool nested) {
            glDisable(GL_SCISSOR_TEST);
            glClear(GL_COLOR_BUFFER_BIT);
            glViewport(117, 41, 785, 453);
            glScissor(509, 120, 45, 230);
            if (nested) glEnable(GL_SCISSOR_TEST);
            reticle.setClipping(clip);
            reticle.draw(viewer::Camera::ViewMode::original, 785, 453, .03f);
            require(bool(glIsEnabled(GL_SCISSOR_TEST)) == nested, "Changed caller scissor enable");
            std::vector<unsigned char> data(785 * 453 * 4);
            glReadPixels(117, 41, 785, 453, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
            return data;
        };
        for (bool nested : {false,true})
            require(offsetOverlay(false,nested) == offsetOverlay(true,nested),
                    "Clipping moved an offset overlay or ignored an existing scissor");
        glDisable(GL_SCISSOR_TEST);
        require(glGetError() == GL_NO_ERROR, "Clipping produced a GL error");
        std::cout << "Crosshair expansion, aspect ratios, scopes and GL state passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; result = 1; }
    glfwDestroyWindow(window); glfwTerminate();
    return result;
}
