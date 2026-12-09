#include "ambient_occlusion.hpp"
#include "particle_draw_state.hpp"
#include "shader_program.hpp"

#include <stdexcept>

namespace viewer {
namespace {
void allocate(GLuint texture, GLenum format, GLenum channels, int width, int height, GLint filter) {
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, channels, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

void attachColor(GLuint framebuffer, GLuint texture) {
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Cannot create ambient occlusion framebuffer");
}
} // namespace

AmbientOcclusion::AmbientOcclusion(const std::filesystem::path& shaders) {
    const auto vertex = shaders / "ambient_occlusion.vert";
    estimate_ = createShaderProgram(vertex, shaders / "ambient_occlusion.frag");
    try {
        apply_ = createShaderProgram(vertex, shaders / "ambient_occlusion_apply.frag");
    } catch (...) {
        glDeleteProgram(estimate_);
        throw;
    }
    projection_ = glGetUniformLocation(estimate_, "projection");
    depthCoefficients_ = glGetUniformLocation(apply_, "depthCoefficients");
    occlusionSampler_ = glGetUniformLocation(apply_, "occlusion");
    glGenVertexArrays(1, &vao_);
    glGenTextures(1, &depth_);
    glGenTextures(1, &occlusion_);
    glGenFramebuffers(1, &halfFramebuffer_);
    glGenFramebuffers(1, &colorFramebuffer_);
}

AmbientOcclusion::~AmbientOcclusion() {
    glDeleteFramebuffers(1, &colorFramebuffer_);
    glDeleteFramebuffers(1, &halfFramebuffer_);
    glDeleteTextures(1, &occlusion_);
    glDeleteTextures(1, &depth_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(apply_);
    glDeleteProgram(estimate_);
}

void AmbientOcclusion::resize(int width, int height, GLenum depthFormat, GLuint sceneColor) {
    width_ = width;
    height_ = height;
    halfWidth_ = (width + 1) / 2;
    halfHeight_ = (height + 1) / 2;
    GLint texture;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    allocate(depth_, depthFormat, GL_DEPTH_COMPONENT, width, height, GL_NEAREST);
    allocate(occlusion_, GL_RG16F, GL_RG, halfWidth_, halfHeight_, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, texture);
    attachColor(halfFramebuffer_, occlusion_);
    // Sampling depth while it is attached to the draw target is undefined.
    // Blend directly into the scene via a color-only view of the same texture.
    attachColor(colorFramebuffer_, sceneColor);
}

void AmbientOcclusion::draw(const glm::mat4& projection, bool reversed, GLuint sceneFramebuffer) const {
    ParticleDrawState state;
    GLint sampler0, sampler1, texture1;
    glGetIntegerv(GL_SAMPLER_BINDING, &sampler0);
    glBindSampler(0, 0);
    glBindTexture(GL_TEXTURE_2D, depth_);
    glActiveTexture(GL_TEXTURE1);
    glGetIntegerv(GL_SAMPLER_BINDING, &sampler1);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture1);
    glBindSampler(1, 0);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glBindVertexArray(vao_);

    // View distance = scale / (window depth + offset). Reversed depth uses
    // zero-to-one clip coordinates, conventional depth uses minus-one-to-one.
    const float offset = reversed ? projection[2][2] : (projection[2][2] - 1.f) * .5f;
    const float scale = reversed ? projection[3][2] : projection[3][2] * .5f;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, halfFramebuffer_);
    glViewport(0, 0, halfWidth_, halfHeight_);
    glUseProgram(estimate_);
    glUniform4f(projection_, 1.f / projection[0][0], 1.f / projection[1][1], offset, scale);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, colorFramebuffer_);
    glViewport(0, 0, width_, height_);
    glBindTexture(GL_TEXTURE_2D, occlusion_);
    glUseProgram(apply_);
    glUniform1i(occlusionSampler_, 1);
    glUniform2f(depthCoefficients_, offset, scale);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_ZERO, GL_SRC_COLOR, GL_ZERO, GL_ONE);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, sceneFramebuffer);
    glBindTexture(GL_TEXTURE_2D, texture1);
    glBindSampler(1, sampler1);
    glBindSampler(0, sampler0);
}
} // namespace viewer
