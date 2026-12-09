#include "flashlight_dust.hpp"
#include "particle_draw_state.hpp"
#include "shader_program.hpp"
#include <glm/gtc/type_ptr.hpp>
#include <cmath>

namespace viewer {

FlashlightDust::FlashlightDust(const std::filesystem::path& directory) {
    program_ = createShaderProgram(directory / "flashlight_dust.vert", directory / "flashlight_dust.frag");
    projectionView_ = glGetUniformLocation(program_, "uProjectionView");
    eye_ = glGetUniformLocation(program_, "uEye");
    time_ = glGetUniformLocation(program_, "uTime");
    lightPosition_ = glGetUniformLocation(program_, "uLightPosition");
    lightDirection_ = glGetUniformLocation(program_, "uLightDirection");
    cone_ = glGetUniformLocation(program_, "uCone");
    pixelScale_ = glGetUniformLocation(program_, "uPixelScale");
    intensity_ = glGetUniformLocation(program_, "uIntensity");
    glGenVertexArrays(1, &vao_);
}

FlashlightDust::~FlashlightDust() {
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(program_);
}

void FlashlightDust::draw(const Camera& camera, const glm::mat4& projection, const FlashlightView& light,
                          const NightLighting& settings, float nightBlend, double seconds, int height) const {
    ParticleDrawState state;
    const auto pointSize = glIsEnabled(GL_PROGRAM_POINT_SIZE);
    glEnable(GL_PROGRAM_POINT_SIZE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
    glUseProgram(program_);
    glBindVertexArray(vao_);
    // Use eye-relative coordinates to preserve subpixel motion far from the origin.
    const auto projectionView = projection * glm::mat4(glm::mat3(camera.view()));
    glUniformMatrix4fv(projectionView_, 1, GL_FALSE, glm::value_ptr(projectionView));
    glUniform3fv(eye_, 1, glm::value_ptr(camera.position()));
    glUniform1f(time_, static_cast<float>(seconds));
    glUniform3fv(lightPosition_, 1, glm::value_ptr(light.position - camera.position()));
    glUniform3fv(lightDirection_, 1, glm::value_ptr(light.direction));
    glUniform2f(cone_, std::cos(glm::radians(settings.outerAngle)), std::cos(glm::radians(settings.innerAngle)));
    glUniform1f(pixelScale_, .5f * height * projection[1][1]);
    glUniform3fv(intensity_, 1, glm::value_ptr(settings.flashlightColor * (.042f * nightBlend)));
    glDrawArrays(GL_POINTS, 0, 3072);
    if (!pointSize) glDisable(GL_PROGRAM_POINT_SIZE);
}

} // namespace viewer
