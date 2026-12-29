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
        const auto& zombie = zombies.instances[id];
        const bool downed = zombie.downed();
        const auto feet = zombies.livingPosition(id);
        const auto parts = downed ? zombies.downedCapsules(id) :
            std::array<ZombieRagdollWorld::Capsule, ragdollPartCount>{};
        for (int sample = 0; sample <= steps; ++sample) {
            const float t = static_cast<float>(sample) / steps;
            auto box = current;
            box.center = glm::mix(previous.center, current.center, t);
            box.rotation = glm::slerp(previous.rotation, current.rotation, t);
            glm::vec3 point(0);
            std::optional<Contact> contact;
            if (downed) {
                // Check the swept bumper against the actual limbs, never
                // against an imaginary upright body at the launch point.
                for (const auto& part : parts) {
                    if (part.radius <= 0) continue;
                    const auto hit = collision.capsuleImpact(box, part.a, part.b, part.radius + .025f);
                    if (hit && (!contact || hit->depth > contact->depth)) contact = hit;
                }
                if (contact) point = contact->point;
            } else {
                contact = collision.impact(box, feet, ZombieCrowd::bodyRadius, ZombieCrowd::bodyHeight, .025f, &point);
            }
            if (!contact) continue;
            const auto& hit = *contact;
            auto normal = glm::vec3(hit.normal.x, 0, hit.normal.z);
            const float length = glm::length(normal);
            if (length < .1f) continue;
            normal /= length;
            const auto bodyCenter = downed ? feet : feet + glm::vec3(0, .9f, 0);
            if (!world.lineOfSight(box.center, bodyCenter)) break;
            const auto velocity = cars.pointVelocity(car, hit.point);
            // Displacement also captures the pre-impact motion when a wall
            // stopped the rigid body during this very physics step.
            const float approach = std::max(glm::dot(velocity, normal), glm::dot(travel / seconds, normal));
            if (approach >= 5.f) {
                const auto launch = normal * (approach * .8f) + glm::vec3(0, .8f, 0);
                if (zombies.knockDown(id, downed ? glm::vec3(0) : launch, animationSeconds)) {
                    zombies.instances[id].vehicleImpactRagdoll = true;
                    cars.damageAt(car, glm::conjugate(box.rotation) * (hit.point - box.center), approach, 75.f);
                    if (!downed) cars.applyImpulse(car, -normal * (75.f * approach * .8f), hit.point);
                }
            } else {
                // Loose bodies already received both sides of their impulse
                // from the shared solver. Only a driven rise needs interruption.
                if (downed && zombie.fallPhase != ZombieFallPhase::rising) break;
                // Inelastic normal impulse from both contact masses. Keep
                // the existing kill test above independent of victim motion.
                const float closing = approach - glm::dot(zombie.locomotionVelocity, normal);
                if (approach > 0 && closing > 0) {
                    const float inverseMass = 1.f / ZombieRagdollWorld::massKg() +
                        cars.contactInverseMass(car, normal, point);
                    const float impulse = closing / inverseMass;
                    const auto solved = downed ? normal * impulse : glm::vec3(0);
                    const ZombieImpact impact{normal * impulse, point, solved, std::nullopt, true};
                    if (zombies.applyImpact(id, impact, animationSeconds)) {
                        if (!downed) cars.applyContactResistance(car, normal, impulse, point);
                        break;
                    }
                }
                if (downed) break;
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
