#pragma once

#include "noise.hpp"

#include <vector>

namespace viewer {

struct PlayerNoiseMotion {
    glm::vec3 feet{0};
    bool grounded = false, swimming = false;
    bool quiet = false; // Crouched or prone.
    float yawDegrees = 0;
    float landingSpeed = 0; // Downward m/s at touchdown in this step.
    bool vaultLanding = false; // Scripted foot plant without a ballistic impact.
};

// Silent simulation events, driven by actual movement in player physics steps.
// Use the locomotion stride interval without loading animation assets.
class PlayerNoiseEmitter {
public:
    std::vector<NoiseEvent> update(float seconds, const PlayerNoiseMotion& before,
                                   const PlayerNoiseMotion& after, bool running,
                                   float depth = 0, bool stroking = false);
    void reset() { footstepPhase_ = 0; wet_ = false; }

private:
    bool wet_ = false;
    double footstepPhase_ = 0; // Fraction of a step; retained across speed changes.
};

} // namespace viewer
