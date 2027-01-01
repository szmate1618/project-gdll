#pragma once

#include <glm/glm.hpp>
#include <cstddef>
#include <optional>

namespace viewer {
class CollisionWorld;
class ZombieCrowd;
class WalkingGroundCache;
class ContactCandidates;
inline constexpr float zombieWallClearanceMeters = .05f; // Extra visual room for animated limbs at steep walls.
inline constexpr float zombieStepHeight = .30f; // Maximum walkable rise or drop in metres.

struct ZombieMovement {
    glm::vec3 feet;
    float travel = 0; // Actual horizontal path length in meters, for animation.
    // First world-space door contact encountered while resolving this move,
    // including moves that subsequently slide or step past the panel.
    std::optional<glm::vec3> doorContact = std::nullopt;
    bool overDrop = false; // The accepted feet have cleared a ledge. Do not snap to the lower floor.
};

// A supported, unobstructed standing capsule directly below this point.
std::optional<glm::vec3> zombieStandingFeet(glm::vec3 above, const CollisionWorld& world);

// Choose a get-up target. A narrow fallen rig can settle closer to a wall
// than a standing body, so allow up to one body radius of lateral correction.
std::optional<glm::vec3> zombieRecoveryFeet(glm::vec3 pelvis, const CollisionWorld& world);

// Scale intentional locomotion, leaving geometric movement probes unchanged.
float zombieWaterSpeed(glm::vec3 feet, const CollisionWorld& world, glm::vec2 heading = {});

// Local spreading needs 3 m of extra horizontal scene clearance. Query nearby
// contacts, ignoring floors/ceilings; no visibility tests or crowd mutation.
bool zombieHasPassingClearance(glm::vec3 feet, const CollisionWorld& world);

// Terrain-following capsule motion against the shared scene and living crowd.
// Queries dynamic props at their current pose without applying impulses. Short
// segments prevent crossing thin barriers; unresolved contacts retain safe feet.
// Does not mutate the crowd index or publish transforms.
// Building walls have 5 cm extra clearance; other obstacles use the body radius.
// A supplied crowd counter shares the neighbor budget across several requests
// belonging to one movement (for example, collision-clipped attack segments).
// Root lunges pass collidePlayers=false because their own continuous player
// sweep selects damage contacts; scene and crowd constraints still apply.
ZombieMovement moveZombieBody(glm::vec3 start, glm::vec3 desired,
                              const CollisionWorld& world,
                              ZombieCrowd* crowd = nullptr, std::size_t id = 0,
                              WalkingGroundCache* groundCache = nullptr,
                              ContactCandidates* contactCache = nullptr,
                              std::size_t* sharedCrowdChecks = nullptr, bool collidePlayers = true);

// Airborne motion and shoves cannot step up or snap down to support.
glm::vec3 moveZombieInAir(glm::vec3 feet, glm::vec3 displacement, const CollisionWorld& world,
                          ZombieCrowd* crowd, std::size_t id);

// Keep takeoff momentum until contact. Velocity is in world m/s, Y up.
// A zero vertical velocity on return means the body has landed.
glm::vec3 advanceZombieFall(glm::vec3 feet, glm::vec3& velocity, float seconds,
                            const CollisionWorld& world, ZombieCrowd* crowd, std::size_t id);
} // namespace viewer
