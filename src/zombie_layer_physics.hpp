#pragma once

#include "zombie_layer.hpp"
#include "zombie_cavity_physics.hpp"
#include "physics_world.hpp"

#include <unordered_map>

namespace viewer {
// Shared by corpse and living rigs. The application steps the world.
struct ZombieLayer::Physics {
    Physics() : Physics(std::make_shared<PhysicsWorld>()) {}
    explicit Physics(std::shared_ptr<PhysicsWorld> shared)
        : simulation(std::move(shared)), world(simulation), cavities(simulation) {}
    std::shared_ptr<PhysicsWorld> simulation;
    ZombieRagdollWorld world;
    ZombieCavityPhysics cavities;
    // Seconds of stagger remaining. Zero denotes an animation-driven attack.
    std::unordered_map<std::size_t, float> livingRigs;
};
} // namespace viewer
