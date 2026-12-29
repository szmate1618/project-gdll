#include "zombie_layer_physics.hpp"
#include "physics_scene.hpp"

namespace viewer {

void ZombieLayer::prepareScenePhysics(PhysicsScene& scene) {
    if (!physics_) return;
    for (const auto id : ragdollIds_) {
        const auto& instance = instances[id];
        if (!instance.removed && instance.physicsRagdoll)
            physics_->world.prepareScenePhysics(instance.ragdollHandle, scene);
    }
}

std::vector<glm::vec3> ZombieLayer::physicsSupportPositions() const {
    std::vector<glm::vec3> positions;
    if (!physics_) return positions;
    positions.reserve((ragdollIds_.size() + physics_->livingRigs.size()) * ragdollPartCount);
    for (const auto& [id, rig] : physics_->livingRigs) {
        const auto& instance = instances[id];
        if (!instance.downed()) continue;
        const auto parts = physics_->world.bodyPositions(instance.ragdollHandle);
        positions.insert(positions.end(), parts.begin(), parts.end());
    }
    for (const auto id : ragdollIds_) {
        const auto& instance = instances[id];
        if (instance.removed || !instance.physicsRagdoll) continue;
        const auto parts = physics_->world.bodyPositions(instance.ragdollHandle);
        positions.insert(positions.end(), parts.begin(), parts.end());
    }
    return positions;
}

} // namespace viewer
