#include "scene_depth.hpp"
#include "rain_renderer.hpp"
#include "shader_program.hpp"
#include "particle_draw_state.hpp"
#include "visibility.hpp"

#include <array>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <glm/gtc/type_ptr.hpp>

namespace viewer {
namespace {
constexpr GLint puddleUnit = 8; // Scene materials, shadows, vegetation and streetlights use 0–7.
constexpr int shelterResolution = 256;
constexpr float shelterSize = 48.0f;
constexpr float texelSize = shelterSize / shelterResolution;
// The rain volume extends 18 m either side of the eye. Leave a margin for
// snapping and the edge samples in rain.vert.
constexpr float recenterDistance = 5.0f;
}

void RainRenderer::Pass::init(const std::filesystem::path& directory, const char* vertex, std::string definitions) {
    definitions += "\n#define MAX_RAIN_BEAMS " + std::to_string(RainBeams::capacity);
    program = createShaderProgram(directory / vertex, directory / "rain.frag", definitions);
    view = glGetUniformLocation(program, "uView");
    projection = glGetUniformLocation(program, "uProjection");
    eye = glGetUniformLocation(program, "uEye");
    time = glGetUniformLocation(program, "uTime");
    shelter = glGetUniformLocation(program, "uShelter");
    map = glGetUniformLocation(program, "uShelterMap");
    nightBlend = glGetUniformLocation(program, "uNightBlend");
    beamCount = glGetUniformLocation(program, "uBeamCount");
    positions = glGetUniformLocation(program, "uBeamPositions[0]");
    directions = glGetUniformLocation(program, "uBeamDirections[0]");
    shapes = glGetUniformLocation(program, "uBeamShapes[0]");
    color = glGetUniformLocation(program, "uFlashlightColor");
    cone = glGetUniformLocation(program, "uFlashlightCone");
}

RainRenderer::RainRenderer(const std::filesystem::path& shaderDirectory, DrawSurfaces drawSurfaces, RainEffects effects)
    : lightning(shaderDirectory), drawSurfaces_(std::move(drawSurfaces)) {
    ParticleDrawState state;
    try {
        streaks_.init(shaderDirectory, "rain.vert");
        if (effects.roofRunoff) {
            runoff_.init(shaderDirectory, "roof_runoff.vert", "#define RUNOFF_SIDE " + std::to_string(runoffSide));
            runoffIntensity_ = glGetUniformLocation(runoff_.program, "uIntensity");
        }
        if (effects.splashes) splashes_.init(shaderDirectory, "rain_splash.vert", "#define RAIN_SPLASH 1");
        if (effects.tireSpray) {
            static_assert(TireSpray::maxCars * 4 * TireSpray::particlesPerWheel <= streakCount);
            spray_.init(shaderDirectory, "tire_spray.vert", "#define TIRE_SPRAY 1\n#define SPRAY_CARS " +
                std::to_string(TireSpray::maxCars) + "\n#define SPRAY_PARTICLES " + std::to_string(TireSpray::particlesPerWheel));
            wheels_ = glGetUniformLocation(spray_.program, "uWheels[0]");
            motion_ = glGetUniformLocation(spray_.program, "uMotion[0]");
        }
        createShelterMap(shaderDirectory);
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
        release();
        throw;
    }
}

RainRenderer::~RainRenderer() { release(); }

void RainRenderer::createShelterMap(const std::filesystem::path& directory) {
    shelterProgram_ = createShaderProgram(directory / "rain_shelter.vert", directory / "rain_shelter.frag");
    shelterModelLocation_ = glGetUniformLocation(shelterProgram_, "uModel");
    shelterWriteLocation_ = glGetUniformLocation(shelterProgram_, "uShelter");
    const bool ground = splashesEnabled() || tireSprayEnabled() || roofRunoffEnabled();
    if (ground) groundLocation_ = glGetUniformLocation(shelterProgram_, "uGround");

    GLint texture, framebuffer;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    glGenTextures(1, &shelterTexture_);
    glBindTexture(GL_TEXTURE_2D, shelterTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, ground ? GL_RG16 : GL_R16, shelterResolution, shelterResolution,
                 0, ground ? GL_RG : GL_RED, GL_UNSIGNED_SHORT, nullptr);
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

RainRenderer::PuddleBinding::PuddleBinding(RainRenderer& rain, glm::vec3 eye, GLint map, GLint shelter,
                                            GLint time, double seconds) {
    rain.updateShelterMap(eye);
    const auto center = *rain.shelterCenter_;
    glUniform1i(map, puddleUnit);
    glUniform4f(shelter, center.x, center.y, center.z, 1.f / shelterSize);
    glUniform1f(time, float(seconds));
    GLint active;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    glActiveTexture(GL_TEXTURE0 + puddleUnit);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture_);
    glGetIntegerv(GL_SAMPLER_BINDING, &sampler_);
    glBindSampler(puddleUnit, 0);
    glBindTexture(GL_TEXTURE_2D, rain.shelterTexture_);
    glActiveTexture(active);
}

RainRenderer::PuddleBinding::~PuddleBinding() {
    GLint active;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    glActiveTexture(GL_TEXTURE0 + puddleUnit);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glBindSampler(puddleUnit, sampler_);
    glActiveTexture(active);
}

void RainRenderer::updateShelterMap(glm::vec3 eye) {
    if (shelterCenter_ && glm::all(glm::lessThanEqual(glm::abs(eye - *shelterCenter_), glm::vec3(recenterDistance))))
        return;
    ParticleDrawState state;
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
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
    hasShelter_ = drawSurfaces_({low, high}, shelterModelLocation_, groundLocation_);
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
    glDeleteProgram(streaks_.program);
    glDeleteProgram(runoff_.program);
    glDeleteProgram(splashes_.program);
    glDeleteProgram(spray_.program);
}

void RainRenderer::draw(const Camera& camera, float aspect, double seconds, float nightBlend,
                        const NightLighting& lighting, const RainBeams& beams, const TireSpray& spray,
                        float intensity) {
    if (!(intensity > 0)) return;
    intensity = glm::min(intensity, 1.f);
    ParticleDrawState state;
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    updateShelterMap(camera.position());
    glBindTexture(GL_TEXTURE_2D, shelterTexture_);
    const auto center = *shelterCenter_;
    const auto view = camera.view();
    const auto projection = sceneProjection(camera, aspect);
    const auto eye = camera.position();
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    // Add light without sorting while preserving framebuffer alpha and depth.
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
    glBindVertexArray(vao_);
    const auto prepare = [&](const Pass& pass) {
        glUseProgram(pass.program);
        glUniform1i(pass.map, 0);
        glUniform4f(pass.shelter, center.x, center.y, center.z, 1.0f / shelterSize);
        glUniformMatrix4fv(pass.view, 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(pass.projection, 1, GL_FALSE, glm::value_ptr(projection));
        glUniform3fv(pass.eye, 1, glm::value_ptr(eye));
        glUniform1f(pass.time, static_cast<float>(seconds));
        glUniform1f(pass.nightBlend, nightBlend);
        glUniform1i(pass.beamCount, beams.count);
        if (beams.count) {
            glUniform4fv(pass.positions, beams.count, glm::value_ptr(beams.positions[0]));
            glUniform4fv(pass.directions, beams.count, glm::value_ptr(beams.directions[0]));
            glUniform4fv(pass.shapes, beams.count, glm::value_ptr(beams.shapes[0]));
            glUniform3fv(pass.color, 1, glm::value_ptr(lighting.flashlightColor));
            glUniform3f(pass.cone, lighting.flashlightRange,
                        std::cos(glm::radians(lighting.innerAngle)), std::cos(glm::radians(lighting.outerAngle)));
        }
    };
    prepare(streaks_);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, GLsizei(streakCount * intensity));
    if (roofRunoffEnabled() && hasShelter_) {
        prepare(runoff_);
        glUniform1f(runoffIntensity_, intensity);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 2 * runoffSide * runoffSide);
    }
    if (splashesEnabled()) {
        prepare(splashes_);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, GLsizei(splashCount * intensity));
    }
    if (tireSprayEnabled() && spray.count) {
        prepare(spray_);
        glUniform4fv(wheels_, 4 * spray.count, glm::value_ptr(spray.wheels[0]));
        glUniform4fv(motion_, spray.count, glm::value_ptr(spray.motion[0]));
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 4 * spray.count * TireSpray::particlesPerWheel);
    }
}

} // namespace viewer
