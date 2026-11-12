#include "tunnel_vision.hpp"

#include "shader_program.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {

float tunnelVisionClearRadius(float bloodLoss) {
    constexpr double pi = 3.14159265358979323846;
    if (!std::isfinite(bloodLoss) || bloodLoss <= .25f) return static_cast<float>(std::sqrt(2.0));
    const double area = 1.25 - std::clamp(double(bloodLoss), .25, 1.0);
    if (area <= pi / 4) return static_cast<float>(std::sqrt(4 * area / pi));

    // Large ellipses extend beyond the screen edges. Invert their area inside
    // the viewport, so even the opening near onset follows the linear rule.
    double low = 1, high = std::sqrt(2.0);
    for (int step = 0; step < 20; ++step) {
        const double radius = (low + high) * .5;
        const double clippedArea = std::sqrt(radius * radius - 1) +
            radius * radius * (std::asin(1 / radius) - pi / 4);
        if (clippedArea < area) low = radius;
        else high = radius;
    }
    return static_cast<float>((low + high) * .5);
}

TunnelVisionRenderer::TunnelVisionRenderer(const std::filesystem::path& shaderDirectory) {
    program_ = createShaderProgram(shaderDirectory / "tunnel-vision.vert", shaderDirectory / "tunnel-vision.frag");
    clearRadiusLocation_ = glGetUniformLocation(program_, "uClearRadius");
    glGenVertexArrays(1, &vao_);
}

TunnelVisionRenderer::~TunnelVisionRenderer() {
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(program_);
}

void TunnelVisionRenderer::draw(float clearRadius) {
    if (!std::isfinite(clearRadius) || clearRadius <= 0) return;
    GLint program = 0, vao = 0, sourceRgb = 0, destinationRgb = 0, sourceAlpha = 0, destinationAlpha = 0;
    GLint equationRgb = 0, equationAlpha = 0;
    GLboolean depthWrite = GL_TRUE, colorWrite[4]{};
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_BLEND_SRC_RGB, &sourceRgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &destinationRgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &sourceAlpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &destinationAlpha);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &equationRgb);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &equationAlpha);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    glGetBooleanv(GL_COLOR_WRITEMASK, colorWrite);
    const auto depth = glIsEnabled(GL_DEPTH_TEST), blend = glIsEnabled(GL_BLEND);
    const auto cull = glIsEnabled(GL_CULL_FACE), scissor = glIsEnabled(GL_SCISSOR_TEST);
    const auto stencil = glIsEnabled(GL_STENCIL_TEST);

    glUseProgram(program_);
    glUniform1f(clearRadiusLocation_, clearRadius);
    glBindVertexArray(vao_);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_BLEND);
    glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    // Black alpha blending changes RGB alone, preserving scene alpha and depth.
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindVertexArray(static_cast<GLuint>(vao));
    glUseProgram(static_cast<GLuint>(program));
    glDepthMask(depthWrite);
    glColorMask(colorWrite[0], colorWrite[1], colorWrite[2], colorWrite[3]);
    glBlendFuncSeparate(static_cast<GLenum>(sourceRgb), static_cast<GLenum>(destinationRgb),
                       static_cast<GLenum>(sourceAlpha), static_cast<GLenum>(destinationAlpha));
    glBlendEquationSeparate(static_cast<GLenum>(equationRgb), static_cast<GLenum>(equationAlpha));
    if (depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (stencil) glEnable(GL_STENCIL_TEST); else glDisable(GL_STENCIL_TEST);
}

} // namespace viewer
