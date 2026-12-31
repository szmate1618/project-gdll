#include "player_noise.hpp"
#include "player_stride.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {

std::vector<NoiseEvent> PlayerNoiseEmitter::update(float seconds, const PlayerNoiseMotion& before,
                                                  const PlayerNoiseMotion& after, bool running,
                                                  float depth, bool stroking) {
    std::vector<NoiseEvent> noises;
    const auto delta = after.feet - before.feet;
    if (!std::isfinite(seconds) || seconds <= 0 || !std::isfinite(glm::length(delta))) return noises;
    const bool wet = depth > .04f;
    const bool entering = wet && !wet_;
    wet_ = wet;
    if (wet) {
        const auto point = after.feet + glm::vec3(0,std::min(depth,1.f),0);
        const bool moving = glm::length(glm::vec2(delta.x,delta.z)) > .1f*seconds;
        const bool falling = delta.y < -2*seconds;
        if ((entering && (falling || moving)) || (!before.grounded && after.grounded && falling)) {
            noises.push_back({point,falling ? 68.f : 51.f,NoiseEvent::Kind::splash});
            footstepPhase_ = 0;
            return noises;
        }
        // Passive flotation and drifting with the current make no stroke noise.
        if (after.swimming ? !stroking : (!after.grounded || !moving)) {
            footstepPhase_ = 0;
            return noises;
        }
        footstepPhase_ += seconds * (after.swimming ? (running ? 1.8 : 1.1) : (running ? 3. : 1.5));
        if (footstepPhase_ >= 1) {
            footstepPhase_ -= 1;
            const float level = (after.swimming ? 54.f : 49.f) + (running ? 7.f : 0) - (depth > 1.25f ? 12.f : 0);
            noises.push_back({point,level,NoiseEvent::Kind::splash});
        }
        return noises;
    }
    if (!before.grounded && after.grounded) {
        if (after.vaultLanding)
            noises.push_back({after.feet, runningFootstepDecibels, NoiseEvent::Kind::landing});
        else if (const auto landing = playerLandingNoise(after.feet, after.landingSpeed))
            noises.push_back(*landing);
        reset();
        return noises;
    }
    const glm::vec2 horizontal(delta.x, delta.z);
    const float speed = glm::length(horizontal) / seconds;
    if (!before.grounded || !after.grounded || after.quiet || speed <= .08f) {
        reset();
        return noises;
    }

    const float yaw = glm::radians(after.yawDegrees);
    const float lateral = std::abs(glm::dot(horizontal, glm::vec2(-std::sin(yaw),std::cos(yaw)))) / seconds;
    const double cadence = 1. / PlayerStride(speed, lateral, 0).interval;
    const double initialPhase = footstepPhase_;
    footstepPhase_ += seconds * cadence;
    for (std::size_t step = 1; footstepPhase_ >= 1.0; ++step) {
        const auto fraction = static_cast<float>(std::clamp((step - initialPhase) / (seconds * cadence), 0.0, 1.0));
        noises.push_back({glm::mix(before.feet, after.feet, fraction),
                          running ? runningFootstepDecibels : walkingFootstepDecibels,
                          NoiseEvent::Kind::footstep});
        footstepPhase_ -= 1.0;
    }
    return noises;
}

} // namespace viewer
