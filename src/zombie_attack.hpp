#pragma once

#include "zombie_perception.hpp"

#include <cstddef>
#include <cstdint>
#include <glm/vec3.hpp>

namespace viewer {
struct ZombieInstance;
struct ZombiePlayer;
class CollisionWorld;

constexpr float zombieAttackDistance = 1.5f; // World-space feet distance, meters.
constexpr float zombieAttackApproachDistance = 1.0f;
constexpr float zombieAttackResumeDistance = 1.2f; // Resume pursuit beyond this spacing after approaching.
constexpr float zombieLungeDistance = 1.5f;
constexpr float zombieLungeSeconds = .15f;
constexpr float zombieLungeSpeed = zombieLungeDistance / zombieLungeSeconds; // m/s before impact.
constexpr float zombieBaseAttackDamage = .1f;

struct ZombieAttackHit {
    std::size_t zombie = 0;
    std::uint32_t player = 0;
    float damage = 0;
    glm::vec3 direction{0}; // World-space strike travel into the player.
    glm::vec3 contact{0}; // World meters at the first accepted contact.
};

// Relative velocity magnitude, normalized to an unobstructed lunge against a
// stationary player. Both input velocities are world-space meters/second.
float zombieAttackDamage(glm::vec3 zombieVelocity, glm::vec3 playerVelocity);
bool zombieInAttackRange(const ZombieInstance& instance, const ZombiePlayer& player);
// Uncached range/FOV/visibility check. Any head, mid-body or feet ray suffices.
// Only a swept hand contact can use the wider cone. Attack starts and body
// lunges always use normal vision. Never trust cached eligibility at impact.
// Counts only rays actually cast, and exits on the first clear ray.
bool canZombieAttack(const ZombieInstance& instance, const ZombiePlayer& player,
                     const CollisionWorld& world, std::size_t& rayCount,
                     ZombieSightCone cone = ZombieSightCone::normal);
} // namespace viewer
