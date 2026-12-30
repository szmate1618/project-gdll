#pragma once

#include "weapon_config.hpp"
#include <cstddef>

namespace viewer {
class Camera;
class PlayerHealth;
struct FPSConfig;
struct PlayerExertion;

// Signed pose blend, -1 lowered, 0 ready, +1 aligned with the sights.
// The sight ray in eye space is (slope.x, slope.y, -1). No change to mouse look.
struct FirearmPose {
    float raise = 0;
    glm::vec2 slope{0};
};

struct FirearmSight {
    FirearmPose pose;
    float spread = 0; // Per-axis random sigma in degrees about the visible sight.
    // Encode the whole shot in the existing pellet-report basis, including lean.
    glm::vec2 shotOffset(const Camera& camera, glm::vec2 randomDegrees) const;
};

// Held aim limits on-foot movement to a deliberate walk.
inline constexpr float aimingMovementScale = .65f;

class WeaponAim {
public:
    // Advance once per simulation step (viewer) or input frame (client).
    // Slot changes discard the old grip. A release can reverse a partial raise.
    void update(float dt, std::size_t slot, bool aiming, bool reloading, float speed);
    FirearmSight sight(const WeaponConfig& weapon, float speed, float posture, const FPSConfig& movement,
                       const PlayerExertion& exertion, const PlayerHealth* health, bool scoped) const;
private:
    std::size_t slot_ = 0;
    float lift_ = 0, breath_ = 0;
    double seconds_ = 0;
};
} // namespace viewer
