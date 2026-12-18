#include "vehicle_zombie_collision.hpp"
#include "vehicle_layer.hpp"
#include "vehicle_collision.hpp"
#include "zombie_layer.hpp"
#include "collision_world.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
void collideVehicleZombies(VehicleLayer& cars, std::size_t car, const BoxPose& previous,
                          ZombieLayer& zombies, const CollisionWorld& world,
                          float seconds, double animationSeconds) {
    if (seconds <= 0) return;
    const auto current = cars.pose(car).chassis;
    const auto& collision = cars.collision(car);
    const auto travel = current.center - previous.center;
    const float distance = glm::length(travel);
    // Broad phase independent of camera/behavior activation. The radius covers
    // the whole body including raised decks, plus an upright zombie.
    std::vector<std::size_t> candidates;
    zombies.queryLivingNear((previous.center + current.center) * .5f, collision.radius + ZombieCrowd::bodyHeight + .025f + distance * .5f, candidates);
    const float turn = 2 * std::acos(std::clamp(std::abs(glm::dot(previous.rotation, current.rotation)), 0.f, 1.f));
    const int steps = std::clamp(static_cast<int>(std::ceil((distance + turn * collision.radius) / .1f)), 1, 64);
    for (const auto id : candidates) {
        const auto feet = glm::vec3(zombies.instances[id].restRoot[3]);
        for (int sample = 0; sample <= steps; ++sample) {
            const float t = static_cast<float>(sample) / steps;
            auto box = current;
            box.center = glm::mix(previous.center, current.center, t);
            box.rotation = glm::slerp(previous.rotation, current.rotation, t);
            const auto contact = collision.impact(box,feet,ZombieCrowd::bodyRadius,ZombieCrowd::bodyHeight,.025f);
            if (!contact) continue;
            const auto& hit = *contact;
            auto normal = glm::vec3(hit.normal.x, 0, hit.normal.z);
            const float length = glm::length(normal);
            if (length < .1f) continue;
            normal /= length;
            const auto bodyCenter = feet + glm::vec3(0, .9f, 0);
            if (!world.lineOfSight(box.center, bodyCenter)) break;
            const auto velocity = cars.pointVelocity(car, hit.point);
            // Displacement also captures the pre-impact motion when a wall
            // stopped the rigid body during this very physics step.
            const float approach = std::max(glm::dot(velocity, normal), glm::dot(travel / seconds, normal));
            if (approach >= 5.f) {
                const auto launch = normal * (approach * .8f) + glm::vec3(0, .8f, 0);
                if (zombies.knockDown(id, launch, animationSeconds)) {
                    zombies.instances[id].vehicleImpactRagdoll = true;
                    cars.damageAt(car, glm::conjugate(box.rotation) * (hit.point - box.center), approach, 75.f);
                    cars.applyImpulse(car, -normal * (75.f * approach * .8f), hit.point);
                }
            } else {
                const auto overlap = collision.impact(current, feet, ZombieCrowd::bodyRadius, ZombieCrowd::bodyHeight, .025f);
                const float depth = overlap ? std::max(hit.depth,overlap->depth) : hit.depth;
                const float push = std::min(.4f, depth + std::max(approach, 0.f) * seconds + .015f);
                const auto moved = zombies.pushLiving(id, normal * push, world);
                const float resistance = glm::length(moved) < push * .5f ? 3500.f * seconds : 75.f * std::max(approach, 0.f);
                // Repeated blocked actors must not kick a nearly stopped car
                // backwards. Contact-point effective mass includes pitch/yaw.
                if (approach > 0) cars.applyContactResistance(car, normal, resistance, hit.point);
            }
            break; // At most one reaction per zombie per car per fixed step.
        }
    }
}
} // namespace
void VehicleZombieCollision::capture(const VehicleLayer& cars) {
    previous_.clear();
    previous_.reserve(cars.simulatedCars().size());
    for (const auto car : cars.simulatedCars()) previous_.push_back(cars.pose(car).chassis);
}
void VehicleZombieCollision::resolve(VehicleLayer& cars, ZombieLayer& zombies, const CollisionWorld& world,
                                    float seconds, double animationSeconds) {
    if (!std::isfinite(seconds) || seconds <= 0) return;
    for (const auto& previous : previous_)
        if (cars.simulating(previous.index))
            collideVehicleZombies(cars, previous.index, previous, zombies, world, seconds, animationSeconds);
    previous_.clear();
}
} // namespace viewer
