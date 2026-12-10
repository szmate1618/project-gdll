#pragma once

#include "zombie_movement.hpp"
#include <glm/vec2.hpp>
#include <cstdint>

namespace viewer {
class ZombieNavigation;

// Short accepted straight segment. Authoritative feet advance smoothly each
// frame; no separate render position or future position enters gameplay indexes.
struct TravelerPlan {
    enum class CrowdMotion : std::uint8_t { straight, adjusted, waiting };
    glm::vec3 target{0}, lastFeet{0};
    std::uint64_t worldId = 0;
    glm::vec2 velocity{0};
    float remaining = 0, fallbackSeconds = 0, startHeight = 0;
    // Distant fallback retains navigation intent for at most 100 ms while the
    // full physical solver and final mesh guards still run each movement step.
    glm::vec2 fallbackVelocity{0}, fallbackTarget{0};
    float fallbackNavigationSeconds = 0;
    // Route that supplied the command retained after a crowd or scene contact.
    std::uint64_t commandPath = 0;
    // A short static obstruction can protrude into a valid baked path.
    // These timers apply only to scenario travel, never ordinary pursuit.
    glm::vec2 sidestepTarget{0};
    float blockedSeconds = 0, sidestepSeconds = 0;
    std::int8_t trunkSide = 0; // Committed tangent, cleared after the one retry.
    bool distant = false, phased = false, fallbackFrameSized = false;
    // A crowd correction invalidates the swept corridor, but the original
    // navigation command still has the same absolute expiry and speed bound.
    CrowdMotion crowdMotion = CrowdMotion::straight;
};
struct TravelerMovement {
    ZombieMovement movement;
    glm::vec2 velocity{0};
};

TravelerMovement moveScenarioTraveler(std::size_t id, glm::vec3 start, float seconds,
    const CollisionWorld& world, ZombieNavigation& navigation, ZombieCrowd& crowd,
    WalkingGroundCache& ground, ContactCandidates& contacts, TravelerPlan& plan,
    bool distant);
} // namespace viewer
