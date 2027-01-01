#pragma once

#include <glm/glm.hpp>
#include <optional>

namespace viewer {
class CollisionWorld;
class ZombieCrowd;
struct ZombieBehavior;

// Local steering for a stalled direct approach. All points use world X/Z
// metres. Neither the fence nor a gap replaces the remembered evidence.
struct ZombieFenceSearch {
    glm::vec2 progressFrom{0};
    glm::vec2 inward{0}, face{0}, waypoint{0};
    float stalled = 0, unseen = 0, refresh = 0, backOff = 0;
    int side = 0; // Zero until a nearby fence actually blocks the approach.
    bool crossing = false;

    bool active() const { return side != 0; }
};

struct FenceSteering {
    std::optional<glm::vec3> waypoint;
    bool disengage = false;
};

FenceSteering zombieFenceDestination(ZombieBehavior& behavior, glm::vec3 feet, glm::vec3 destination,
                                     const CollisionWorld& world, ZombieCrowd& crowd, float seconds);
} // namespace viewer
