#include "sky_renderer.hpp"
#include "cloud_field.hpp"
#include "cloud_renderer.hpp"
#include "shader_program.hpp"
#include "weather.hpp"
#include <fstream>
#include <glm/gtc/type_ptr.hpp>
#include <iterator>
#include <stdexcept>

namespace viewer {

SkyFog::SkyFog(glm::vec3 color, const Atmosphere& atmosphere, float eyeY)
    : horizon(color), haze(atmosphere.startDistance, glm::max(0.f, atmosphere.density)) {
    const auto& layer = atmosphere.groundFog;
    const float height = glm::max(layer.height, .001f);
    ground = {1.f - (eyeY - layer.baseHeight) / height, layer.startDistance / height,
              height * glm::max(0.f, layer.density)};
}

void SkyFogUniforms::locate(GLuint program) {
    horizon = glGetUniformLocation(program, "uHorizon");
    ground = glGetUniformLocation(program, "uSkyGround");
    haze = glGetUniformLocation(program, "uSkyHaze");
}

void SkyFogUniforms::set(const SkyFog& fog) const {
    glUniform3fv(horizon, 1, glm::value_ptr(fog.horizon));
    glUniform3fv(ground, 1, glm::value_ptr(fog.ground));
    glUniform2fv(haze, 1, glm::value_ptr(fog.haze));
}

SkyRenderer::SkyRenderer(const std::filesystem::path& shaders, bool clouds) {
    std::ifstream source(shaders / "sky_fog.glsl");
    if (!source) throw std::runtime_error("Cannot open sky_fog.glsl");
    const std::string fog(std::istreambuf_iterator<char>(source), {});
    if (clouds) clouds_ = std::make_unique<CloudRenderer>(shaders, fog);
    sky_ = createShaderProgram(shaders / "sky.vert", shaders / "sky.frag", fog);
    try {
        disc_ = createShaderProgram(shaders / "sky_disc.vert", shaders / "sky_disc.frag", fog);
        stars_ = createShaderProgram(shaders / "stars.vert", shaders / "stars.frag", fog);
        rainbow_ = createShaderProgram(shaders / "rainbow.vert", shaders / "rainbow.frag", fog);
    } catch (...) {
        glDeleteProgram(stars_);
        glDeleteProgram(disc_);
        glDeleteProgram(sky_);
        throw;
    }
    skyFog_.locate(sky_);
    discFog_.locate(disc_);
    starFog_.locate(stars_);
    rainbowFog_.locate(rainbow_);
    rays_ = glGetUniformLocation(sky_, "uRays");
    band_ = glGetUniformLocation(sky_, "uBand");
    zenith_ = glGetUniformLocation(sky_, "uZenith");
    light_ = glGetUniformLocation(sky_, "uLight");
    glow_ = glGetUniformLocation(sky_, "uGlow");
    gridStep_ = glGetUniformLocation(sky_, "uGridStep");
    discProjection_ = glGetUniformLocation(disc_, "uProjectionView");
    discLight_ = glGetUniformLocation(disc_, "uLight");
    discColor_ = glGetUniformLocation(disc_, "uColor");
    discPhase_ = glGetUniformLocation(disc_, "uPhase");
    starProjection_ = glGetUniformLocation(stars_, "uProjectionView");
    starMoon_ = glGetUniformLocation(stars_, "uMoon");
    starBrightness_ = glGetUniformLocation(stars_, "uBrightness");
    rainbowProjection_ = glGetUniformLocation(rainbow_, "uProjectionView");
    rainbowSun_ = glGetUniformLocation(rainbow_, "uSun");
    glGenVertexArrays(1, &vao_);
}

SkyRenderer::~SkyRenderer() {
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(disc_);
    glDeleteProgram(stars_);
    glDeleteProgram(rainbow_);
    glDeleteProgram(sky_);
}

void SkyRenderer::draw(const glm::mat4& view, const glm::mat4& projection, const DayNightLighting& lighting,
                       const SkyFog& fog, const WeatherState& weather, double seconds) const {
    // All palette values below are display RGB, like the scene clear color.
    const auto horizon = fog.horizon;
    const float overcast = weather.overcast;
    const auto sun = glm::normalize(lighting.sun.direction);
    const float twilight = (1.f - glm::smoothstep(0.f, .32f, sun.y)) * glm::smoothstep(-.105f, 0.f, sun.y);
    const bool moon = sun.y < -.06f;
    // The projected terminator sweeps across the disc, then reverses sides.
    const float litFraction = moon ? moonLitFraction(lighting.moonPhase) : 1.f;
    const auto light = moon ? -sun : sun;
    const float visibility = moon ? glm::smoothstep(.06f, .18f, light.y)
                                  : glm::smoothstep(-.06f, .01f, sun.y);
    // The clear gradient already includes the scattering of a fair-weather
    // sky. Fade to the local fog profile for storms and dense custom layers.
    const float clear = lighting.clearSkyWeight(overcast, weather.mist);
    const float opticalDepth = glm::max(fog.ground.z, 120.f * fog.haze.y);
    const float thin = clear * (1.f - glm::smoothstep(.15f, .55f, opticalDepth));
    const float day = 1.f - glm::smoothstep(.08f, .73f, lighting.nightBlend);
    // The upper sky and cloud tops stay sunlit after the ground turns
    // blue. Let the last peach light fade just below the horizon.
    const float highSun = glm::smoothstep(.27f, .75f, sun.y);
    const float goldenHour = twilight * glm::smoothstep(-.05f, .035f, sun.y);
    const SkyBlend sky{day, highSun, goldenHour, lighting.nightBlend, thin};
    const auto daylightBand = glm::mix(glm::vec3(.97f, .86f, .74f), glm::vec3(.849f, .86f, .852f), highSun);
    const auto band = sky.color({.255f, .326f, .459f}, daylightBand, {.62f, .443f, .414f});
    const auto low = glm::mix(horizon, band, clear);
    const auto daylightBlue = glm::mix(glm::vec3(.202f, .413f, .637f), glm::vec3(.173f, .405f, .692f), highSun);
    const auto upper = sky.color({.059f, .092f, .17f}, daylightBlue, {.244f, .28f, .444f});
    const auto zenith = glm::mix(horizon * glm::mix(glm::vec3(.25f, .37f, .65f),
                                                   glm::vec3(.58f, .66f, .76f), overcast), upper, clear);
    auto glow = moon ? glm::vec3(.13f, .19f, .29f) * visibility
                     : glm::mix(glm::vec3(.46f, .40f, .29f), glm::vec3(.83f, .38f, .085f), twilight) * visibility;
    glow *= glm::mix(1.f, .18f, overcast) * litFraction * glm::mix(1.f, .65f, clear);
    // Rotate a ray through each corner of the current lens. The same rotation
    // projects stars, so neither the sky nor stars have any translation parallax.
    glm::mat3 rays = glm::transpose(glm::mat3(view));
    rays[0] /= projection[0][0];
    rays[1] /= projection[1][1];
    rays[2] *= -1.f;
    glDisable(GL_BLEND);
    glBindVertexArray(vao_);
    glUseProgram(sky_);
    glUniformMatrix3fv(rays_, 1, GL_FALSE, glm::value_ptr(rays));
    skyFog_.set(fog);
    glUniform3fv(band_, 1, glm::value_ptr(low));
    glUniform3fv(zenith_, 1, glm::value_ptr(zenith));
    glUniform3fv(light_, 1, glm::value_ptr(light));
    glUniform4f(glow_, glow.r, glow.g, glow.b, thin);
    constexpr int columns = 96, rows = 54;
    glUniform2f(gridStep_, 2.f / columns, 2.f / rows);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 2 * (columns + 1), rows);

    const auto rotation = projection * glm::mat4(glm::mat3(view));
    if (overcast < 1.f && visibility > 0.f && litFraction > 0.f) {
        const auto color = moon ? glm::vec3(.86f, .91f, 1.f)
                                : glm::mix(glm::vec3(1, .995f, .91f), glm::vec3(1, .935f, .69f), twilight);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        glUseProgram(disc_);
        // Match the halo's mix(transmission, 1, thin) by pre-blending
        // the disc's fog endpoint. Dense fog and night retain full extinction.
        auto discFog = fog;
        discFog.horizon = glm::mix(horizon, color, thin);
        discFog_.set(discFog);
        glUniformMatrix4fv(discProjection_, 1, GL_FALSE, glm::value_ptr(rotation));
        glUniform4f(discLight_, light.x, light.y, light.z,
                    moon ? CloudField::moonRadius : CloudField::sunRadius);
        glUniform4f(discColor_, color.r, color.g, color.b, visibility * (1.f - overcast));
        glUniform2f(discPhase_, 2.f * litFraction - 1.f, lighting.moonPhase < 4 ? 1.f : -1.f);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    if (overcast < 1.f && sun.y < 0.f) {
        const auto pointSize = glIsEnabled(GL_PROGRAM_POINT_SIZE);
        glEnable(GL_PROGRAM_POINT_SIZE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        glUseProgram(stars_);
        starFog_.set(fog);
        glUniformMatrix4fv(starProjection_, 1, GL_FALSE, glm::value_ptr(rotation));
        glUniform4f(starMoon_, -sun.x, -sun.y, -sun.z, litFraction);
        glUniform1f(starBrightness_, glm::smoothstep(0.f, .16f, -sun.y) * (1.f - overcast));
        glDrawArrays(GL_POINTS, 0, 1450);
        if (!pointSize) glDisable(GL_PROGRAM_POINT_SIZE);
    }
    if (clouds_ && weather.clouds > 0)
        clouds_->draw(rays, light * (visibility * litFraction), fog, sky, weather, seconds);
    // Sunlit drops sit in front of the clouds. Above 43 degrees of solar
    // elevation even the outer edge of the bow is below the horizon.
    if (weather.rain > 0.f && overcast < 1.f && sun.y > .035f && sun.y < .682f) {
        const float strength = .19f * glm::smoothstep(0.f, .14f, weather.rain)
                                    * glm::smoothstep(0.f, .22f, 1.f - overcast)
                                    * glm::smoothstep(.035f, .14f, sun.y);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
        glUseProgram(rainbow_);
        rainbowFog_.set(fog);
        glUniformMatrix4fv(rainbowProjection_, 1, GL_FALSE, glm::value_ptr(rotation));
        glUniform4f(rainbowSun_, sun.x, sun.y, sun.z, strength);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 2 * (128 + 1));
    }
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

} // namespace viewer
