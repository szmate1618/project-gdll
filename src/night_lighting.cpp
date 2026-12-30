#include "night_lighting.hpp"
#include "cloud_field.hpp"
#include "day_night.hpp"
#include "muzzle_flash.hpp"
#include "weather.hpp"

#include <cmath>

namespace viewer {
namespace {
// Diffuse light fills the sky before the disc clears the horizon. Crossfade
// over the same six degrees as the last blue twilight in dayNightLighting.
float nightWeight(const DayNightLighting& lighting) {
    return glm::smoothstep(0.f, glm::sin(glm::radians(6.f)), -lighting.sun.direction.y);
}
}

float moonLitFraction(unsigned phase) {
    return .5f * (1.f + glm::cos(glm::radians(45.f * phase)));
}

void applyMoonlight(DayNightLighting& lighting, const WeatherState& weather, double seconds) {
    const float night = nightWeight(lighting);
    if (night == 0.f) return;
    const float phase = moonLitFraction(lighting.moonPhase);
    if (phase <= 0.f) return;
    // A passing cloud hides the disc but the rest of the sky still scatters
    // moonlight. At full overcast keep the original ten percent diffuse fill.
    const auto disc = CloudField(weather, seconds).transmission(-lighting.sun.direction, CloudField::moonRadius);
    const float sky = .10f + .90f * glm::mix(1.f - weather.overcast, disc, .6f);
    const float strength = phase * night * sky * (1.f - .45f * weather.mist);

    // The outdoor grade cools the bounce again. Leave some warmth in the
    // materials and keep the tree cards darker than the air behind them.
    lighting.moonlight.sky = glm::vec3(.035f, .057f, .095f) * strength;
    lighting.moonlight.ground = glm::vec3(.016f, .023f, .026f) * strength;
    lighting.moonlight.foliage = glm::vec3(.023f, .039f, .066f) * strength;
    lighting.sun.skyAmbient += lighting.moonlight.sky;
    lighting.sun.groundAmbient += lighting.moonlight.ground;
    lighting.unlitColor += lighting.moonlight.foliage;
    lighting.fogColor += glm::vec3(.014f, .026f, .049f) * strength;
}

void DarkAdaptation::apply(DayNightLighting& lighting, float dt, bool heldLight, glm::vec3 eye,
                           const std::vector<MuzzleFlashLight>& explosions) {
    const float darkness = nightWeight(lighting);
    if (darkness == 0.f) {
        adapted_ = 0.f;
        return;
    }

    // A held beam leaves the periphery partly adapted. Recover 95% of the
    // remaining sensitivity in 25 seconds, lose it in about two.
    const float target = darkness * (heldLight ? .32f : 1.f);
    const float rate = target > adapted_ ? .12f : 1.5f;
    adapted_ += (target - adapted_) * (1.f - std::exp(-dt * rate));

    // A pulse limits sensitivity at its peak. Repeated samples of the same
    // flash must not compound the loss at high frame rates.
    float glare = lighting.lightning.brightness;
    for (const auto& blast : explosions) {
        const float reach = 1.f - glm::smoothstep(0.f, blast.range, glm::distance(eye, blast.position));
        glare = glm::max(glare, reach * glm::smoothstep(0.f, 12.f, blast.color.r));
    }
    adapted_ = glm::min(adapted_, 1.f - .90f * glare);

    // Lift only the dim surroundings. An additive fill keeps torchlight,
    // lightning and the warm pools of street lighting at their own exposure.
    const float lift = adapted_ * darkness;
    lighting.sun.skyAmbient += glm::vec3(.014f, .022f, .033f) * lift;
    lighting.sun.groundAmbient += glm::vec3(.008f, .010f, .012f) * lift;
    lighting.unlitColor += glm::vec3(.010f, .016f, .026f) * lift;
    lighting.fogColor += glm::vec3(.003f, .005f, .010f) * lift;
}

} // namespace viewer
