#include "cloud_renderer.hpp"
#include "shader_program.hpp"
#include "weather.hpp"
#include <algorithm>
#include <cmath>
#include <glm/gtc/noise.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <vector>

namespace viewer {
namespace {
constexpr int size = 512;

// A seamless tile shared by both layers. Bake the density and its slopes
// together so lighting the billows needs no neighboring samples at runtime.
std::vector<glm::u8vec4> cloudTile() {
    std::vector<float> density(size * size);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            auto uv = glm::vec2(x, y) / float(size);
            const glm::vec2 warp(glm::perlin(uv * 4.f, glm::vec2(4)),
                                 glm::perlin(uv * 4.f + 13.f, glm::vec2(4)));
            uv = glm::fract(uv + .042f * warp);
            float value = 0.f, weight = .44f;
            for (float scale = 6; scale <= 192; scale *= 2) {
                value += weight * glm::perlin(uv * scale, glm::vec2(scale));
                weight *= .56f;
            }
            density[y * size + x] = .5f + value;
        }
    }
    const auto at = [&](int x, int y) { return density[((y + size) % size) * size + (x + size) % size]; };
    std::vector<glm::u8vec4> tile(size * size);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const auto slope = [&](int dx, int dy) {
                return at(x - dx, y - dy) - at(x + dx, y + dy);
            };
            const auto gradient = glm::vec2(slope(2, 0), slope(0, 2)) +
                                  glm::vec2(slope(10, 0), slope(0, 10)) * .5f;
            const float broad = .25f * (at(x - 9, y) + at(x + 9, y) + at(x, y - 9) + at(x, y + 9));
            const auto data = glm::vec4(at(x, y), .5f + gradient, .5f + at(x, y) - broad);
            tile[y * size + x] = glm::u8vec4(255.f * glm::clamp(data, 0.f, 1.f));
        }
    }
    return tile;
}

// Unit zero can still hold a cached town material or a vegetation sampler.
struct CloudTextureBinding {
    GLint active, texture, sampler;
    explicit CloudTextureBinding(GLuint tile) {
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
        glBindSampler(0, 0);
        glBindTexture(GL_TEXTURE_2D, tile);
    }
    ~CloudTextureBinding() {
        glBindTexture(GL_TEXTURE_2D, GLuint(texture));
        glBindSampler(0, GLuint(sampler));
        glActiveTexture(GLenum(active));
    }
};

void drawCloudRows(const glm::mat3& rays) {
    // At NDC row y the highest ray across the viewport has vertical component
    // intercept + slope*y. Clouds have zero opacity for every downward ray.
    const float intercept = rays[2].y + std::abs(rays[0].y);
    const float slope = rays[1].y;
    if (intercept >= std::abs(slope) || slope == 0.f || glIsEnabled(GL_SCISSOR_TEST)) {
        glDrawArrays(GL_TRIANGLES, 0, 3);
        return;
    }

    GLint viewport[4], saved[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetIntegerv(GL_SCISSOR_BOX, saved);
    // Keep the original triangle and interpolation, with two guard rows for
    // rounding and texture derivatives at the horizon.
    const float fraction = std::max(0.f, .5f + .5f * intercept / std::abs(slope));
    const int rows = std::min(viewport[3], int(std::ceil(fraction * viewport[3])) + 2);
    const int bottom = viewport[1] + (slope > 0.f ? viewport[3] - rows : 0);
    glEnable(GL_SCISSOR_TEST);
    glScissor(viewport[0], bottom, viewport[2], rows);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glScissor(saved[0], saved[1], saved[2], saved[3]);
    glDisable(GL_SCISSOR_TEST);
}
} // namespace

CloudRenderer::CloudRenderer(const std::filesystem::path& shaders, std::string_view fogSource) {
    const auto tile = cloudTile();
    program_ = createShaderProgram(shaders / "clouds.vert", shaders / "clouds.frag", fogSource);
    fog_.locate(program_);
    rays_ = glGetUniformLocation(program_, "uRays");
    drift_ = glGetUniformLocation(program_, "uDrift");
    light_ = glGetUniformLocation(program_, "uLight");
    shade_ = glGetUniformLocation(program_, "uShade");
    highlight_ = glGetUniformLocation(program_, "uHighlight");
    cover_ = glGetUniformLocation(program_, "uCover");
    glGenTextures(1, &texture_);
    CloudTextureBinding binding(texture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, tile.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D);
}

CloudRenderer::~CloudRenderer() {
    glDeleteTextures(1, &texture_);
    glDeleteProgram(program_);
}

void CloudRenderer::draw(const glm::mat3& rays, glm::vec3 light, const SkyFog& fog, const SkyBlend& sky,
                         const WeatherState& weather, double seconds) const {
    // Display RGB. Keep cooler bases under the sunlit edges. Storms
    // inherit the local horizon, including the diffuse lightning pulse.
    const auto tint = glm::mix(glm::vec3(1.13f, 1.03f, .86f), glm::vec3(1.075f, 1.05f, 1.04f), sky.highSun);
    const auto base = sky.color({.207f, .248f, .378f}, glm::vec3(.59f, .69f, .81f) * tint, {.34f, .29f, .43f});
    const auto rim = sky.color({.295f, .302f, .388f}, glm::vec3(1.f, 1.f, .99f) * tint, {1.04f, .66f, .43f});
    const auto weatherTint = [&](glm::vec3 lit, glm::vec3 night, glm::vec3 storm) {
        const auto fair = glm::mix(lit, night, sky.night * (1.f - sky.thinAir));
        return glm::mix(fair, fog.horizon * storm, weather.overcast);
    };
    const auto shade = weatherTint(base, {.018f, .030f, .061f}, {.37f, .40f, .46f});
    const auto highlight = weatherTint(rim, {.11f, .155f, .25f}, {.94f, .95f, .98f});
    auto cloudFog = fog;
    const auto horizon = sky.color({.21f, .21f, .33f}, {.68f, .735f, .798f}, {.49f, .376f, .405f});
    cloudFog.horizon = glm::mix(fog.horizon, horizon, sky.thinAir);
    const auto offset = [seconds](double speed) { return float(std::fmod(seconds * speed, 1.)); };
    CloudTextureBinding binding(texture_);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glUseProgram(program_);
    fog_.set(cloudFog);
    glUniformMatrix3fv(rays_, 1, GL_FALSE, glm::value_ptr(rays));
    glUniform4f(drift_, offset(.0042), offset(.0013), offset(.0015), offset(-.0008));
    glUniform3fv(light_, 1, glm::value_ptr(light));
    glUniform3fv(shade_, 1, glm::value_ptr(shade));
    glUniform3fv(highlight_, 1, glm::value_ptr(highlight));
    glUniform4f(cover_, glm::mix(.48f, .14f, weather.overcast), glm::mix(.66f, .48f, weather.overcast),
                weather.overcast, weather.clouds);
    drawCloudRows(rays);
}
} // namespace viewer
