#pragma once

#include <glm/glm.hpp>
#include <array>
#include <optional>
#include <vector>

namespace viewer {
class CollisionWorld;
struct PlayerStride;
struct StairFlight;

// World-space metres, Y up. The sole is the contact point below the ankle.
struct PlayerFootPose {
    glm::vec3 sole{}, normal{0, 1, 0};
    float yawDegrees = 0;
};
// Local metres from the sole under the ankle, +X left, +Z toward the toes.
inline constexpr std::array<glm::vec3, 4> playerSoleCorners{{
    {.05f, 0, .20f}, {-.05f, 0, .20f}, {.05f, 0, -.07f}, {-.05f, 0, -.07f}
}};

// Borrow the current scene for a single pose update. Ordinary slopes and
// physical steps work without any additional floorplan information.
struct PlayerGround {
    PlayerGround(const CollisionWorld& scene, const std::vector<StairFlight>* flights = nullptr)
        : world(scene), stairs(flights) {}
    const CollisionWorld& world;
    const std::vector<StairFlight>* stairs;

    std::optional<PlayerFootPose> landing(glm::vec3 point, float yaw) const;
    const StairFlight* flightAt(glm::vec3 root) const;
    void clearTerrain(PlayerFootPose& foot, const PlayerFootPose& from, const PlayerFootPose& goal) const;
private:
    std::optional<PlayerFootPose> terrainLanding(glm::vec3 point, float yaw) const;
};

void fitStairStride(const StairFlight& flight, PlayerStride& stride, glm::vec3 velocity);
glm::vec3 stairTarget(const StairFlight& flight, glm::vec3 predicted, const PlayerFootPose* walkingSupport);
void stairSwing(const StairFlight& flight, PlayerFootPose& foot, const PlayerFootPose& from,
                const PlayerFootPose& goal, float progress);
} // namespace viewer
