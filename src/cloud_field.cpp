#include "cloud_field.hpp"
#include "weather.hpp"

#include <cmath>
#include <glm/gtc/noise.hpp>

namespace viewer {
namespace {
constexpr int size = CloudField::size;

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

// Match the sky's GL_REPEAT and bilinear texel centres at full resolution.
// Sampling here avoids a GPU readback and works with the disc off screen.
glm::vec4 sample(const std::vector<glm::u8vec4>& tile, glm::vec2 uv) {
    const auto p = glm::fract(uv) * float(size) - .5f;
    const auto i = glm::ivec2(glm::floor(p));
    const auto f = glm::fract(p);
    const auto texel = [&](int x, int y) {
        return glm::vec4(tile[((i.y + y + size) % size) * size + (i.x + x + size) % size]);
    };
    return glm::mix(glm::mix(texel(0,0), texel(1,0), f.x),
                    glm::mix(texel(0,1), texel(1,1), f.x), f.y) / 255.f;
}
} // namespace

const std::vector<glm::u8vec4>& CloudField::tile() {
    static const auto data = cloudTile();
    return data;
}

CloudField::CloudField(const WeatherState& weather, double seconds) {
    const auto offset = [seconds](double speed) { return float(std::fmod(seconds * speed, 1.)); };
    drift = {offset(.0042), offset(.0013), offset(.0015), offset(-.0008)};
    cover = {glm::mix(.48f, .14f, weather.overcast), glm::mix(.66f, .48f, weather.overcast),
             weather.overcast, weather.clouds};
}

float CloudField::transmission(glm::vec3 direction, float radius) const {
    const float clear = 1.f - cover.z;
    if (clear <= 0.f || cover.w <= 0.f) return clear;
    const auto& data = tile();
    const auto opacity = [&](glm::vec3 ray) {
        // Keep the projection, two-layer opacity and horizon fade in sync with clouds.frag.
        const float h = glm::max(0.f, ray.y);
        const auto uv = glm::vec2(ray.x, ray.z) * (.32f / (h + .20f));
        const auto low = sample(data, uv + glm::vec2(drift));
        const auto high = sample(data, glm::mat2(.62f,-.51f,.23f,1.65f) * uv + glm::vec2(drift.z,drift.w) + .37f);
        const float wisps = glm::clamp(4.f * (high.r + .45f * (high.a - .5f) - .48f), 0.f, 1.f);
        const float density = low.r + .12f * (high.r - .5f);
        const float bank = glm::smoothstep(cover.x, cover.y, density);
        const float veil = glm::mix(.40f * wisps, .68f, cover.z);
        return (bank + (1.f - bank) * veil) * glm::smoothstep(.012f, .19f, h);
    };

    // Spatial averaging stays smooth when time is frozen, skipped or rewound.
    const auto n = glm::normalize(direction);
    const auto axis = std::abs(n.y) < .99f ? glm::vec3(0,1,0) : glm::vec3(1,0,0);
    const auto right = glm::normalize(glm::cross(axis, n));
    const auto up = glm::cross(n, right);
    float sum = 0.f;
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x)
            if (x*x + y*y <= 4)
                sum += opacity(glm::normalize(n + (.5f * radius) * (float(x) * right + float(y) * up)));
    return clear * (1.f - cover.w * (sum / 13.f));
}
} // namespace viewer
