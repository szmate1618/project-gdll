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
    struct Recovery {
        glm::mat4 root{1}, transform{1};
        std::vector<glm::mat4> from, to;
        float elapsed = 0;
    };
    struct LivingRig {
        float remaining = 0; // Planted stagger only.
        float fallenSeconds = 0, quietSeconds = 0, retrySeconds = 0;
        float resistance = 0;
        std::unique_ptr<Recovery> recovery;
        glm::vec3 pushMeters{0};
        float pushRemaining = 0;
        static constexpr float pushSeconds = .25f;
    };
    std::unordered_map<std::size_t, ZombieMomentum> impacts;
    std::unordered_map<std::size_t, LivingRig> livingRigs;
};
} // namespace viewer
