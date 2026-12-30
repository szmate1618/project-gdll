#include "weather.hpp"
#include "cloud_field.hpp"
#include "day_night.hpp"
#include <cmath>
#include <cstdint>

namespace viewer {
namespace {
// Give each four-minute interval its own timing and character. A calm gap
// at either end makes adjacent fronts meet smoothly, even across a time jump.
WeatherState forecast(double seconds) {
    constexpr double interval = 240.;
    auto seed = static_cast<std::uint32_t>(std::fmod(std::floor(seconds / interval), 0x1p32));
    seed ^= seed >> 16;
    seed *= 0x7feb352du;
    seed ^= seed >> 15;
    seed *= 0x846ca68bu;
    seed ^= seed >> 16;

    const float start = 6.f + float((seed >> 8) & 31u);
    const float duration = 220.f - float((seed >> 16) & 63u) - start;
    const float t = (float(std::fmod(seconds, interval)) - start) / duration;
    const auto band = [t](float rise, float high, float low, float end) {
        return glm::smoothstep(rise, high, t) * (1.f - glm::smoothstep(low, end, t));
    };
    WeatherState state;
    // The opening front is a storm. Later intervals also allow a shower,
    // a dry breeze, an overcast spell or a still bank of mist.
    const auto kind = (seed >> 22) & 7u;
    if (kind == 7) {
        state.mist = band(0, .28f, .68f, 1);
        state.clouds = .45f * state.mist;
        state.overcast = .32f * state.mist;
        return state;
    }
    const bool storm = kind <= 1;
    const bool shower = kind == 2 || kind == 3;
    const bool wet = storm || shower;
    state.clouds = band(0, .22f, .76f, 1);
    state.overcast = band(.12f, .36f, .64f, .9f) * (wet ? 1.f : kind == 4 ? .8f : .15f);
    state.wind = band(.04f, .31f, .56f, .85f) * (storm ? 1.f : shower ? .62f : .85f);
    state.debris = state.wind * (wet ? 1.f - glm::smoothstep(.3f, .43f, t) : 1.f);
    if (wet) {
        const float peak = storm ? 1.f : .43f;
        state.rain = band(.32f, .46f, .59f, .75f) * peak;
        // Same onset as the rain, then drain into the clear part of this
        // front. Absolute time keeps late joins and sleep jumps consistent.
        state.roadWetness = band(.32f, .46f, .69f, .97f) * peak;
        state.mist = band(.62f, .79f, .83f, 1) * (storm ? .86f : .53f);
    }
    return state;
}
} // namespace

WeatherState WeatherOptions::at(double seconds) const {
    WeatherState state;
    if (changing && seconds > 0 && std::isfinite(seconds)) state = forecast(seconds);
    // Explicit effect switches keep their effect on throughout the forecast.
    if (rain) state.rain = state.roadWetness = state.overcast = 1.f;
    if (clouds) state.clouds = 1.f;
    if (treeWind) state.wind = 1.f;
    if (fogPatches) state.mist = 1.f;
    if (windDebris) state.debris = 1.f;
    return state;
}

Atmosphere WeatherState::atmosphere(Atmosphere base) const {
    // Scale the map's original profile, retaining the local height datum.
    base.density *= 1.f + 2.5f * rain + 5.f * mist;
    base.groundFog.density *= .16f + .5f * rain + 1.15f * mist;
    return base;
}

void WeatherState::applyLighting(DayNightLighting& lighting, double seconds, bool lightning) const {
    const float cover = overcast * (1.f - lighting.nightBlend);
    if (lighting.sun.direction.y > 0.f) {
        const auto disc = CloudField(*this, seconds).transmission(lighting.sun.direction, CloudField::sunRadius);
        // Let the last sliver fade to exact zero so the renderer can skip
        // both caster selection and the entire sun pass behind a thick bank.
        lighting.sun.color *= disc * glm::smoothstep(.015f, .10f, disc);
    }
    lighting.sun.skyAmbient *= 1.f - .20f * cover;
    lighting.sun.groundAmbient *= 1.f - .15f * cover;
    lighting.unlitColor *= 1.f - .30f * cover;
    lighting.fogColor *= 1.f - .36f * cover;
    if (lightning && rain > .75f) applyRainLightning(lighting, seconds);
}
} // namespace viewer
