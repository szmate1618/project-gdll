#pragma once

#include <glm/glm.hpp>
#include <cstdint>
#include <optional>

namespace viewer {
struct ZombieBehavior;
struct ZombieInstance;
class CollisionWorld;

// A short movement intent within chasing, owned only by active behaviors.
// Targets use world meters; bearings are unit X/Z directions. Deadlines use
// simulation seconds.
struct ZombieFlanking {
    glm::vec2 initialBearing{0};
    glm::vec3 initialTarget{0};
    double untilSeconds = 0, nextDecisionSeconds = 0;
    float stalledSeconds = 0;
    std::uint32_t attempts = 0;
    int side = 0; // Zero for direct pursuit; -1/+1 retain the selected circling side.

    void cancel() { side = 0; stalledSeconds = 0; }
};

// Congested visible pursuers occasionally circle their remembered target, then
// close in. Uses previous solved progress and scene clearance, with no extra
// crowd scans, visibility rays or navigation requests. The returned waypoint
// must still pass through normal terrain, scene and crowd collision.
std::optional<glm::vec3> zombieFlankDestination(ZombieBehavior& behavior, const ZombieInstance& instance,
                                              const CollisionWorld& world, float seconds, double now);
} // namespace viewer
