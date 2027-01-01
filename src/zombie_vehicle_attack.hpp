#pragma once

#include "vehicle_panels.hpp"

namespace viewer {
class CollisionWorld;
class ZombieBehaviorPool;
struct ZombieBehavior;
struct ZombiePlayer;

// A short approach to a window observed on an occupied car. The waypoints
// are world metres and stay fixed when the player disappears from view.
struct ZombieVehicleApproach {
    std::size_t car = SIZE_MAX;
    VehiclePart window = VehiclePart::None;
    glm::vec3 stance{0}, aim{0};
    double reviewAt = 0;
};

// Returns a destination for ordinary locomotion. At the window, hold stance
// and use the normal melee cycle, irrespective of whether glass remains.
std::optional<glm::vec3> zombieWindowDestination(ZombieBehavior& behavior, glm::vec3 feet,
    const ZombiePlayer& player, const CollisionWorld& world, const ZombieBehaviorPool& neighbors, double now);
bool atZombieWindow(const ZombieVehicleApproach& approach, glm::vec3 feet);
} // namespace viewer
