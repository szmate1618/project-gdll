#include "day_night.hpp"

#include <cmath>
#include <stdexcept>

namespace viewer {
namespace {
void validateHour(double hour) {
    if (!std::isfinite(hour) || hour < 0.0 || hour >= 24.0)
        throw std::invalid_argument("Time of day must be in [0, 24) hours");
}

float elevationBlend(float lowDegrees, float highDegrees, float sunY) {
    return glm::smoothstep(std::sin(glm::radians(lowDegrees)),
                           std::sin(glm::radians(highDegrees)), sunY);
}
}

DayNightLighting dayNightLighting(double hour, const SunLighting& day,
                                 const NightLighting& night, const Atmosphere& atmosphere) {
    validateHour(hour);
    const double angle = (hour - 6.0) * glm::radians(15.0);
    const float height = static_cast<float>(std::sin(angle));
    DayNightLighting result;
    result.sun = day;
    // A tilted orbit avoids the light-view up-axis singularity at noon. This
    // is an artistic cycle, not a geographic/date-based solar calculation.
    result.sun.direction = glm::normalize(glm::vec3(static_cast<float>(std::cos(angle)),
                                                   0.85f * height, 0.30f * height));
    const float sunY = result.sun.direction.y;
    const float daylight = elevationBlend(-6.0f, 15.0f, sunY);
    const float direct = elevationBlend(4.0f, 12.0f, sunY);
    const float highSun = elevationBlend(8.0f, 30.0f, sunY);
    const auto warmSun = day.color * glm::vec3(1.15f, 0.65f, 0.38f);
    result.sun.color = glm::mix(warmSun, day.color, highSun) * direct;
    result.sun.skyAmbient = glm::mix(night.skyAmbient, day.skyAmbient, daylight);
    result.sun.groundAmbient = glm::mix(night.groundAmbient, day.groundAmbient, daylight);
    result.fogColor = glm::mix(night.fogColor, atmosphere.color, daylight);
    const float twilight = elevationBlend(-6.0f, 0.0f, sunY) *
                           (1.0f - elevationBlend(0.0f, 15.0f, sunY));
    // The low sun still warms roofs and cloud edges. In the shade the
    // scattered light turns indigo before the last daylight disappears.
    result.fogColor = glm::mix(result.fogColor, glm::vec3(.069f, .103f, .212f), .89f * twilight);
    result.sun.skyAmbient *= glm::mix(glm::vec3(1), glm::vec3(.78f, .96f, 1.24f), twilight);
    result.unlitColor = glm::mix(night.skyAmbient, glm::vec3(1.0f), daylight);
    result.unlitColor *= glm::mix(glm::vec3(1), glm::vec3(.72f, .90f, 1.20f), twilight);
    result.nightBlend = 1.0f - daylight;
    return result;
}

void DayNightLighting::gradeSunlight() {
    // Express the palette relative to the reference sun so the day/night
    // curve, cloud cover and lightning still modulate the incident light.
    const SunLighting reference;
    const float warmth = 1.f - .48f * glm::smoothstep(0.f, .68f, sun.direction.y);
    const auto cool = glm::mix(glm::vec3(.79f, .95f, 1.29f), glm::vec3(.63f, .82f, 1.29f), warmth);
    const auto direct = glm::mix(glm::vec3(1.22f, 1.04f, .83f), glm::vec3(1.41f, 1.08f, .72f), warmth);
    sun.color *= glm::vec3(.78f, .74f, .66f) / reference.color * direct;
    const auto skyGrade = glm::mix(cool * glm::vec3(.25f, .29f, .35f) / reference.skyAmbient,
                                   glm::vec3(.98f, 1.09f, 1.22f), nightBlend);
    const auto groundGrade = glm::mix(cool * glm::vec3(.13f, .12f, .10f) / reference.groundAmbient,
                                      glm::vec3(.77f, 1.17f, 1.86f), nightBlend);
    sun.skyAmbient *= skyGrade;
    sun.groundAmbient *= groundGrade;
    moonlight.sky *= skyGrade;
    moonlight.ground *= groundGrade;
}

void applyRainLightning(DayNightLighting& lighting, double animationSeconds) {
    // One isolated strike per interval. Derive the offset from the interval
    // itself so frozen captures and time jumps never need a running timer.
    const double interval = std::floor(animationSeconds / 18.0);
    const double peak = interval * 18.0 + 8.0 + 4.5 * std::sin(interval * 2.4);
    const float t = static_cast<float>(animationSeconds - peak);
    if (!(t > -.08f && t < .52f)) return;
    // A short return stroke retraces the same channel while the diffuse
    // light fades smoothly. Keep both strokes on the same animation clock.
    const float primary = glm::smoothstep(-.05f, 0.f, t) * (1.f - glm::smoothstep(.035f, .15f, t));
    const float secondary = glm::smoothstep(.17f, .20f, t) * (1.f - glm::smoothstep(.20f, .32f, t));
    // Mix the interval once for the bolt shape, distance and thunder variation.
    auto seed = static_cast<std::uint32_t>(std::fmod(std::abs(interval), 0x1p32));
    seed ^= seed >> 16;
    seed *= 0x7feb352du;
    seed ^= seed >> 15;
    seed *= 0x846ca68bu;
    lighting.lightning.seed = seed ^ (seed >> 16);
    lighting.lightning.brightness = primary + .78f * secondary;
    const float strength = glm::smoothstep(-.08f, 0.f, t) * (1.f - glm::smoothstep(0.f, .52f, t));
    const auto flash = glm::vec3(.56f, .71f, 1.f) * strength;
    lighting.fogColor += flash * .42f;
    lighting.sun.skyAmbient += flash * .62f;
    lighting.sun.groundAmbient += flash * .17f;
    lighting.unlitColor += flash * .45f;
}

glm::vec3 dayNightDisplayTint(const DayNightLighting& lighting) {
    const auto linear = glm::max(lighting.unlitColor, glm::vec3(0));
    return glm::mix(12.92f * linear,
                    1.055f * glm::pow(linear, glm::vec3(1.0f / 2.4f)) - 0.055f,
                    glm::greaterThanEqual(linear, glm::vec3(0.0031308f)));
}

} // namespace viewer
