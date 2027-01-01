#pragma once

#include <glm/glm.hpp>

namespace viewer {
class CollisionWorld;
class ZombieBehaviorPool;
class ZombieCrowd;
struct ZombieBehavior;
struct ZombieInstance;

// Local to a remembered goal. Activity can propagate through a queue, but
// only this actor's own travel renews the allowance for repeated impacts.
struct ZombieInvestigationRecovery {
    double localSince = -1, activeAt = -1, checkAt = 0; // Simulation seconds
    glm::vec2 areaOrigin{0}, anchor{0}; // World X/Z metres
    glm::vec2 retreat{0}; // Unit direction while recovering, otherwise zero

    void struck(double now);
    bool stalled(double now) const { return activeAt >= 0 && now - activeAt >= 3.; }
};

// Capture the accepted feet and strongest physical blocker after movement.
void trackInvestigation(ZombieBehavior& behavior, glm::vec3 feet, double now,
                        const ZombieCrowd& crowd, const ZombieBehaviorPool& pool);

enum class InvestigationStep { proceed, recovering, finished };
InvestigationStep recoverInvestigation(ZombieBehavior& behavior, ZombieInstance& instance,
                                      double now, float seconds, const CollisionWorld& world, ZombieCrowd& crowd);
} // namespace viewer
