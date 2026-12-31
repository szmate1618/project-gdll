#include "noise.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {

float noiseLevelAt(const NoiseEvent& noise, glm::vec3 listener) {
    const auto offset = glm::dvec3(listener) - glm::dvec3(noise.position);
    const double distance = glm::length(offset);
    if (!std::isfinite(noise.decibels) || !std::isfinite(distance))
        return -std::numeric_limits<float>::infinity();
    return static_cast<float>(noise.decibels - 20.0 * std::log10(std::max(distance, 1.0)));
}

std::optional<NoiseEvent> playerLandingNoise(glm::vec3 feet, float speed) {
    if (!std::isfinite(speed) || speed <= 0) return {};
    // Express impact speed as equivalent free-fall metres at normal gravity.
    // The final step's displacement is clipped by ground contact and snapping.
    const float drop = speed * speed / (2.f * 9.81f);
    if (drop < .05f) return {};
    const auto level = [drop](float low, float high, float from, float to) {
        return glm::mix(from, to, (drop - low) / (high - low));
    };
    const float db = drop < .20f ? level(.05f, .20f, 35, 40) :
                     drop < .50f ? level(.20f, .50f, 40, 47) :
                     drop < 1.f  ? level(.50f, 1.f, 47, 52) :
                     drop < 3.f  ? level(1.f, 3.f, 52, 60) : 60.f;
    return NoiseEvent{feet, db, NoiseEvent::Kind::landing};
}

std::optional<NoiseEvent> zombieImpactNoise(glm::vec3 position, float speed) {
    if (!std::isfinite(speed) || speed < .8f) return {};
    return NoiseEvent{position, std::min(70.f, 55.f + 20.f * std::log10(speed / 2.f)),
        NoiseEvent::Kind::zombieImpact, NoiseAudience::playersOnly};
}

} // namespace viewer
