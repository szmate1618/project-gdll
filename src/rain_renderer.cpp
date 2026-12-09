#include "scene_depth.hpp"
#include "rain_renderer.hpp"
#include "shader_program.hpp"
#include "flashlight.hpp"
#include "visibility.hpp"

#include <array>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>
#include <utility>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
constexpr int shelterResolution = 256;
constexpr float shelterSize = 48.0f;
constexpr float texelSize = shelterSize / shelterResolution;
// The rain volume extends 18 m either side of the eye. Leave a margin for
// snapping and the edge samples in rain.vert.
constexpr float recenterDistance = 5.0f;
}

RainRenderer::RainRenderer(const std::filesystem::path& shaderDirectory, DrawShelter drawShelter)
    : drawShelter_(std::move(drawShelter)) {
    GLint previousVao = 0, previousBuffer = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previousBuffer);
    try {
        program_ = createShaderProgram(shaderDirectory / "rain.vert", shaderDirectory / "rain.frag");
        createShelterMap(shaderDirectory);
        viewLocation_ = glGetUniformLocation(program_, "uView");
        projectionLocation_ = glGetUniformLocation(program_, "uProjection");
        eyeLocation_ = glGetUniformLocation(program_, "uEye");
        timeLocation_ = glGetUniformLocation(program_, "uTime");
        nightBlendLocation_ = glGetUniformLocation(program_, "uNightBlend");
        lightPositionLocation_ = glGetUniformLocation(program_, "uFlashlightPosition");
        directionLocation_ = glGetUniformLocation(program_, "uFlashlightDirection");
        colorLocation_ = glGetUniformLocation(program_, "uFlashlightColor");
        coneLocation_ = glGetUniformLocation(program_, "uFlashlightCone");
        std::mt19937 random(0x7261696e);
        std::uniform_real_distribution<float> unit(0.0f, 1.0f);
        std::array<glm::vec4, streakCount> seeds;
        for (auto& seed : seeds) seed = {unit(random), unit(random), unit(random), 0.85f + 0.3f * unit(random)};
        glGenVertexArrays(1, &vao_);
        glGenBuffers(1, &seeds_);
        glBindVertexArray(vao_);
        glBindBuffer(GL_ARRAY_BUFFER, seeds_);
        glBufferData(GL_ARRAY_BUFFER, sizeof(seeds), seeds.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(glm::vec4), nullptr);
        glVertexAttribDivisor(0, 1);
    } catch (...) {
        glBindVertexArray(static_cast<GLuint>(previousVao));
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(previousBuffer));
        release();
        throw;
    }
    glBindVertexArray(static_cast<GLuint>(previousVao));
    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(previousBuffer));
}

RainRenderer::~RainRenderer() { release(); }

void RainRenderer::createShelterMap(const std::filesystem::path& directory) {
    shelterProgram_ = createShaderProgram(directory / "rain_shelter.vert", directory / "rain_shelter.frag");
    shelterModelLocation_ = glGetUniformLocation(shelterProgram_, "uModel");
    shelterWriteLocation_ = glGetUniformLocation(shelterProgram_, "uShelter");
    shelterReadLocation_ = glGetUniformLocation(program_, "uShelter");
    shelterTextureLocation_ = glGetUniformLocation(program_, "uShelterMap");

    GLint texture, framebuffer;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    glGenTextures(1, &shelterTexture_);
    glBindTexture(GL_TEXTURE_2D, shelterTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16, shelterResolution, shelterResolution, 0, GL_RED, GL_UNSIGNED_SHORT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenFramebuffers(1, &shelterFramebuffer_);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, shelterFramebuffer_);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, shelterTexture_, 0);
    const auto status = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
    glBindTexture(GL_TEXTURE_2D, texture);
    if (status != GL_FRAMEBUFFER_COMPLETE) throw std::runtime_error("Cannot create rain shelter framebuffer");
}

void RainRenderer::updateShelterMap(glm::vec3 eye) {
    if (shelterCenter_ && glm::all(glm::lessThanEqual(glm::abs(eye - *shelterCenter_), glm::vec3(recenterDistance))))
        return;
    // Keep texels fixed in the world across refreshes, even at negative coordinates.
    const auto center = glm::round(eye / texelSize) * texelSize;
    const auto low = center - shelterSize * .5f;
    auto high = center + shelterSize * .5f;
    high.y = std::numeric_limits<float>::max(); // Tall roofs saturate above all visible drops.

    GLint framebuffer, viewport[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    glGetIntegerv(GL_VIEWPORT, viewport);
    const auto scissor = glIsEnabled(GL_SCISSOR_TEST);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, shelterFramebuffer_);
    glViewport(0, 0, shelterResolution, shelterResolution);
    const GLfloat empty[4] = {};
    glClearBufferfv(GL_COLOR, 0, empty);
    // Highest surface wins. A color attachment keeps this independent of
    // conventional vs reversed scene depth, including when switching modes.
    glBlendEquation(GL_MAX);
    glUseProgram(shelterProgram_);
    glUniform4f(shelterWriteLocation_, center.x, center.y, center.z, 1.0f / shelterSize);
    drawShelter_({low, high}, shelterModelLocation_);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    shelterCenter_ = center;
}

void RainRenderer::release() noexcept {
    glDeleteFramebuffers(1, &shelterFramebuffer_);
    glDeleteTextures(1, &shelterTexture_);
    if (shelterProgram_) glDeleteProgram(shelterProgram_);
    glDeleteBuffers(1, &seeds_);
    glDeleteVertexArrays(1, &vao_);
    if (program_) glDeleteProgram(program_);
}

void RainRenderer::draw(const Camera& camera, float aspect, double seconds, float nightBlend,
                        const NightLighting& lighting) {
    GLint program = 0, vao = 0, sourceRgb = 0, destRgb = 0, sourceAlpha = 0, destAlpha = 0;
    GLint equationRgb = 0, equationAlpha = 0;
    GLboolean depthWrite = GL_TRUE;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_BLEND_SRC_RGB, &sourceRgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &destRgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &sourceAlpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &destAlpha);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &equationRgb);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &equationAlpha);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWrite);
    const auto depthTest = glIsEnabled(GL_DEPTH_TEST);
    const auto blend = glIsEnabled(GL_BLEND);
    const auto cull = glIsEnabled(GL_CULL_FACE);

    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    updateShelterMap(camera.position());
    GLint activeTexture, texture;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    glBindTexture(GL_TEXTURE_2D, shelterTexture_);
    glUseProgram(program_);
    glUniform1i(shelterTextureLocation_, 0);
    const auto center = *shelterCenter_;
    glUniform4f(shelterReadLocation_, center.x, center.y, center.z, 1.0f / shelterSize);
    const auto view = camera.view();
    const auto projection = sceneProjection(camera, aspect);
    const auto eye = camera.position();
    const auto light = flashlightView(camera, lighting);
    glUniformMatrix4fv(viewLocation_, 1, GL_FALSE, glm::value_ptr(view));
    glUniformMatrix4fv(projectionLocation_, 1, GL_FALSE, glm::value_ptr(projection));
    glUniform3fv(eyeLocation_, 1, glm::value_ptr(eye));
    glUniform1f(timeLocation_, static_cast<float>(seconds));
    glUniform1f(nightBlendLocation_, nightBlend);
    glUniform3fv(lightPositionLocation_, 1, glm::value_ptr(light.position));
    glUniform3fv(directionLocation_, 1, glm::value_ptr(light.direction));
    glUniform3fv(colorLocation_, 1, glm::value_ptr(lighting.flashlightColor));
    glUniform3f(coneLocation_, lighting.flashlightRange,
                std::cos(glm::radians(lighting.innerAngle)), std::cos(glm::radians(lighting.outerAngle)));
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    // Sparse reflections add light without requiring a sorted particle list.
    // Preserve framebuffer alpha and the scene depth buffer for overlays.
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
    glBindVertexArray(vao_);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, streakCount);

    glBindTexture(GL_TEXTURE_2D, texture);
    glActiveTexture(activeTexture);
    glBindVertexArray(static_cast<GLuint>(vao));
    glUseProgram(static_cast<GLuint>(program));
    glDepthMask(depthWrite);
    if (depthTest) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    glBlendFuncSeparate(static_cast<GLenum>(sourceRgb), static_cast<GLenum>(destRgb),
                        static_cast<GLenum>(sourceAlpha), static_cast<GLenum>(destAlpha));
    glBlendEquationSeparate(static_cast<GLenum>(equationRgb), static_cast<GLenum>(equationAlpha));
}

} // namespace viewer
