#include "zombie_update_profile.hpp"
#include "zombie_chase.hpp"
#include "zombie_layer.hpp"
#include "zombie_movement.hpp"
#include "zombie_melee_attack.hpp"
#include "door_layer.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace viewer {
namespace {
constexpr double tau = 6.283185307179586;
constexpr float startAnimationSpeed = .20f, stopAnimationSpeed = .10f; // m/s.
constexpr float animationHoldSeconds = .15f;
constexpr float locomotionTurnSpeed = static_cast<float>(tau / 2); // 180 degrees/s.
}

void stopZombieLocomotion(ZombieInstance& instance) {
    instance.walking = false;
    if (!instance.falling) instance.locomotionVelocity = glm::vec3(0);
    instance.blockedAnimationSeconds = instance.animationRestartSeconds = 0;
}

bool turnZombieToward(ZombieInstance& instance, glm::vec2 direction, float seconds) {
    const float yaw = std::atan2(instance.restRoot[2].x, instance.restRoot[2].z);
    const float targetYaw = std::atan2(direction.x, direction.y);
    const float delta = std::remainder(targetYaw - yaw, static_cast<float>(tau));
    const float maxTurn = static_cast<float>(tau / 4) * seconds;
    const bool aligned = std::abs(delta) <= maxTurn + 1e-5f;
    const float nextYaw = aligned ? targetYaw : yaw + std::clamp(delta, -maxTurn, maxTurn);
    const auto feet = glm::vec3(instance.restRoot[3]);
    instance.restRoot = glm::rotate(glm::translate(glm::mat4(1), feet), nextYaw, {0, 1, 0});
    instance.transform = instance.restTransform = instance.restRoot * instance.chaseNormalization;
    stopZombieLocomotion(instance);
    return aligned;
}

void applyZombieLocomotion(ZombieInstance& instance, glm::vec2 desiredVelocity,
                           const ZombieMovement& movement, float speed, float seconds) {
    zombie_profile::Timer timer(zombie_profile::Stage::locomotionPose);
    const auto start = glm::vec3(instance.restRoot[3]);
    const auto feet = movement.feet;
    instance.locomotionVelocity = seconds > 0 ? (feet - start) / seconds : glm::vec3(0);
    instance.falling = movement.overDrop;
    if (instance.falling) instance.locomotionVelocity.y = 0;
    const float magnitude = glm::length(desiredVelocity);
    const auto direction = magnitude > 1e-8f ? desiredVelocity / magnitude : glm::vec2(0);
    const float step = magnitude * seconds;
    const auto travelled = glm::vec2(feet.x - start.x, feet.z - start.z);
    const float travel = glm::length(travelled);
    const float threshold = instance.walking ? stopAnimationSpeed : startAnimationSpeed;
    const bool locomotion = travel >= threshold * seconds && glm::dot(travelled, direction) > 0;
    instance.animationRestartSeconds = std::max(0.f, instance.animationRestartSeconds - seconds);
    if (locomotion) {
        instance.blockedAnimationSeconds = 0;
        if (instance.animationRestartSeconds == 0) instance.walking = true;
    } else if (instance.walking) {
        instance.blockedAnimationSeconds += seconds;
        if (instance.blockedAnimationSeconds >= animationHoldSeconds) {
            instance.walking = false;
            instance.animationRestartSeconds = animationHoldSeconds;
        }
    }
    const bool smallAdjustment = travel < .02f && travel < step * .5f;
    if (feet != start || (locomotion && !smallAdjustment)) {
        const float yaw = std::atan2(instance.restRoot[2].x, instance.restRoot[2].z);
        float nextYaw = yaw;
        // Tiny contact slides may go backward or sideways. Keep their physical
        // clearance correction without reorienting the whole animated body.
        if (locomotion && !smallAdjustment) {
            const float targetYaw = std::atan2(travelled.x, travelled.y);
            const float delta = std::remainder(targetYaw - yaw, static_cast<float>(tau));
            const float turn = locomotionTurnSpeed * seconds;
            nextYaw += std::clamp(delta, -turn, turn);
        }
        if (feet != start || nextYaw != yaw) {
            instance.restRoot = glm::rotate(glm::translate(glm::mat4(1), feet), nextYaw, {0, 1, 0});
            instance.transform = instance.restTransform = instance.restRoot * instance.chaseNormalization;
        }
    }
    // A door can reopen just as pursuit expires. Hold the run clip briefly
    // during the slowdown so a fresh sighting doesn't flash a few walk frames.
    const bool running = speed > 1.2f;
    if (instance.walking && running) instance.animationRestartSeconds = animationHoldSeconds;
    if (!instance.walking || running || instance.animationRestartSeconds == 0) instance.running = running;
    // Advance the selected authored clip by actual travel time, excluding any
    // leftover step after arrival. No per-character skeleton is evaluated here.
    if (speed > 0 && instance.walking && locomotion) instance.walkSeconds += movement.travel / speed;
}

bool approachZombieDoor(ZombieInstance& instance, const AnimatedModel& asset,
                        glm::vec3 destination, float step, const CollisionWorld& world,
                        ZombieCrowd& crowd, std::size_t id, std::optional<glm::vec3>& contact) {
    const auto* doors = world.doors();
    if (!doors || !asset.attackLeftClip || !asset.attackRightClip || step <= 0) return false;
    const auto feet = glm::vec3(instance.restRoot[3]);
    const auto chest = feet + glm::vec3(0, 1.2f, 0);
    destination.y = chest.y;
    const float limit = maximumZombieDoorReach + step;
    std::optional<glm::vec3> face;
    float distance = limit;
    const glm::vec3 extent(limit, 0, limit);
    for (const auto& door : doors->colliders(chest - extent, chest + extent)) {
        // Check the intended crossing of the live panel, on either side.
        // A door beside the route must not narrow an open passage.
        const auto inverse = glm::conjugate(door.rotation);
        const auto from = inverse * (chest - door.center);
        const auto to = inverse * (destination - door.center);
        const auto half = door.halfExtents;
        const float side = from.z >= 0 ? 1.f : -1.f;
        const float gap = std::abs(from.z) - half.z;
        const float into = side * (from.z - to.z);
        const bool released = doors->restraint(door.door).broken;
        if (gap <= 0 || gap > distance || std::abs(from.y) > half.y ||
            into <= 0 || into + ZombieCrowd::bodyRadius < gap ||
            std::abs(glm::mix(from.x, to.x, std::min(1.f, gap / into))) > half.x) continue;
        const bool pushingOpen = !released && ZombieCrowd::isSingleFileDoor(half.x) &&
            (side > 0) == doors->panel(door.door).inward && std::abs(doors->angle(door.door)) > glm::radians(15.f);
        if (!released && !pushingOpen && std::abs(from.x) > half.x) continue;
        const auto normal = door.rotation * glm::vec3(0, 0, side);
        auto point = chest - normal * gap;
        if (released) {
            // Follow the obstruction along the route as the loose panel swings away.
            point = glm::mix(chest, destination, gap / into);
        } else if (pushingOpen) {
            // The nearest point slides into the hinge as the door opens.
            // Aim 70% across the live panel, leaving room for the swipe.
            point = door.center + door.rotation * glm::vec3(.4f * half.x, from.y, side * half.z);
        }
        const float reachDistance = glm::length(point - chest);
        if (reachDistance < 1e-5f || reachDistance > distance) continue;
        // Stop just short of the panel so world-coordinate rounding cannot
        // turn the door itself into an intervening obstacle.
        if (!world.lineOfSight(chest, point + normal * .005f)) continue;
        distance = reachDistance;
        face = point;
    }
    if (!face) return false;
    const float reach = zombieDoorReach(asset, instance);
    if (reach <= ZombieCrowd::bodyRadius || distance > reach + step) return false;

    // A closing door may already be inside arm's reach. Take bounded steps
    // away from it, respecting the same walls, support and crowd as pursuit.
    const auto direction = (*face - chest) / distance;
    const float travel = std::clamp(distance - reach, -step, step);
    const auto movement = moveZombieBody(feet, feet + direction * travel, world, &crowd, id);
    if (movement.overDrop) return false;
    stopZombieLocomotion(instance);
    instance.restRoot[3] = glm::vec4(movement.feet, 1);
    instance.transform = instance.restTransform = instance.restRoot * instance.chaseNormalization;
    const float remaining = distance - glm::dot(movement.feet - feet, direction);
    if (remaining <= reach + .001f && (remaining >= reach - .001f || movement.travel < .001f))
        contact = face;
    return true;
}

bool moveZombieToward(ZombieInstance& instance, const AnimatedModel& asset,
                      glm::vec3 target, float speed, float seconds,
                      const CollisionWorld& world, double /*animationSeconds*/,
                      ZombieCrowd* crowd, std::size_t id,
                      WalkingGroundCache* groundCache, ContactCandidates* contactCache,
                      std::optional<glm::vec3>* doorContact) {
    if (doorContact) doorContact->reset();
    auto start = glm::vec3(instance.restRoot[3]);
    if (instance.falling) {
        start = advanceZombieFall(start, instance.locomotionVelocity, seconds, world, crowd, id);
        instance.restRoot[3] = glm::vec4(start, 1);
        instance.transform = instance.restTransform = instance.restRoot * instance.chaseNormalization;
        instance.falling = instance.locomotionVelocity.y < 0;
        if (instance.falling) return false;
    }
    const glm::vec2 toTarget(target.x - start.x, target.z - start.z);
    if (glm::length(toTarget) <= 1e-4f) {
        stopZombieLocomotion(instance);
        return true;
    }
    const auto doorway = crowd ? crowd->doorwayDestination(id, target, world) : std::nullopt;
    const auto destination = doorway.value_or(target);
    const glm::vec2 horizontal(destination.x - start.x, destination.z - start.z);
    const float distance = glm::length(horizontal);
    if (distance <= 1e-4f) {
        stopZombieLocomotion(instance);
        return false; // Waiting at a queue point is not arrival at the target.
    }
    const auto forward = horizontal / distance;
    auto direction = crowd && !doorway ? crowd->chaseDirection(id, horizontal) : forward;
    // Stay single-file near walls, doors and props instead of steering two
    // followers side by side into a narrow opening. This is a contact query,
    // never a new line-of-sight observation or a change to target memory.
    if (direction != forward && !zombieHasPassingClearance(start, world)) direction = forward;
    const float step = std::min(speed * zombieWaterSpeed(start,world,direction) * seconds, distance);
    if (doorContact && crowd && approachZombieDoor(instance, asset, destination, step, world, *crowd, id, *doorContact))
        return false;
    const auto movement = moveZombieBody(start,
        start + glm::vec3(direction.x * step, 0, direction.y * step), world, crowd, id, groundCache, contactCache);
    if (doorContact) *doorContact = movement.doorContact;
    applyZombieLocomotion(instance, direction * (seconds > 0 ? step / seconds : 0.f), movement, speed, seconds);
    return !instance.falling &&
        glm::length(glm::vec2(target.x - movement.feet.x, target.z - movement.feet.z)) <= 1e-4f;
}

} // namespace viewer
