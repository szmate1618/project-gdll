#include "zombie_layer_physics.hpp"
#include "zombie_ragdoll_pose.hpp"
#include "floorplan_layer.hpp"
#include "physics_scene.hpp"

#include <box3d/box3d.h>
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
// Most evictions have no corpses. Query the actual bodies, since a carried
// limb or loose contents can be far outside the original actor's bounds.
bool hasCorpseParts(const PhysicsWorld& simulation, const HouseFloorplan& plan) {
    const auto lo = plan.minimum - glm::vec3(1);
    const auto hi = plan.maximum + glm::vec3(1);
    auto filter = b3DefaultQueryFilter();
    filter.maskBits = ragdollBodyCategory | zombieContentsCategory;
    bool found = false;
    b3World_OverlapAABB(simulation.id(), {{lo.x,lo.y,lo.z}, {hi.x,hi.y,hi.z}}, filter,
        [](b3ShapeId, void* context) {
            *static_cast<bool*>(context) = true;
            return false;
        }, &found);
    return found;
}
}

bool ZombieLayer::Physics::createRig(ZombieInstance& instance, const AnimatedModel& asset, glm::vec3 velocity) {
    const auto feet = glm::vec3(instance.restRoot[3]);
    const float yaw = std::atan2(instance.restRoot[2].x, instance.restRoot[0].x);
    RagdollPose reference, initial;
    const bool mapped = makeZombieRagdollPoses(instance, asset, reference, initial);
    instance.ragdollHandle = mapped ? world.create(feet, yaw, velocity, reference, initial) :
                                      world.create(feet, yaw, velocity);
    return mapped;
}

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
    positions.reserve(physics_->livingRigs.size() * ragdollPartCount);
    for (const auto& [id, rig] : physics_->livingRigs) {
        const auto& instance = instances[id];
        if (!instance.downed()) continue;
        const auto parts = physics_->world.bodyPositions(instance.ragdollHandle);
        positions.insert(positions.end(), parts.begin(), parts.end());
    }
    return positions;
}

bool ZombieLayer::releaseInterior(const HouseFloorplan& plan, const std::function<bool()>& releaseOthers) {
    if (!physics_ || ragdollIds_.empty() || !hasCorpseParts(*physics_->simulation, plan))
        return !releaseOthers || releaseOthers();
    auto& world = physics_->world;
    std::vector<std::size_t> inside;
    const auto lo = plan.minimum - glm::vec3(1);
    const auto hi = plan.maximum + glm::vec3(1);
    const auto nearby = [&](glm::vec3 p) {
        return glm::all(glm::greaterThanEqual(p, lo)) && glm::all(glm::lessThanEqual(p, hi));
    };
    for (const auto id : ragdollIds_) {
        const auto& instance = instances[id];
        if (instance.removed || !instance.physicsRagdoll) continue;
        const auto handle = instance.ragdollHandle;
        const auto parts = world.bodyPositions(handle);
        const bool contained = nearby(parts.front()) &&
            std::all_of(parts.begin(), parts.end(), [&](auto p) { return plan.containsInterior(p); });
        if (!physics_->cavities.canUnload(id, plan, contained)) return false;
        if (!contained) {
            // A limb can be carried away from its owner or straddle a doorway.
            // Retain the same one-metre support margin as the living rigs.
            for (const auto p : parts) if (nearby(p) && plan.distanceSquared(p) <= 1.f) return false;
            continue;
        }
        if (!world.sleeping(handle)) return false;
        std::size_t joints = 0;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const auto body = world.bodyId(handle, RagdollPart(i));
            if (b3Body_GetType(body) != b3_dynamicBody || physics_->simulation->isGrabbed(body) ||
                physics_->simulation->isCraftingHeld(body)) return false;
            joints += b3Body_GetJointCount(body);
        }
        // The anatomical joints form a tree, minus one edge after severing.
        if (joints != 2 * (parts.size() - 1 - (instance.severedJoint >= 0))) return false;
        inside.push_back(id);
    }
    if (releaseOthers && !releaseOthers()) return false;
    for (const auto id : inside) {
        auto& instance = instances[id];
        auto& record = physics_->dormant[id];
        record.building = plan.name;
        for (std::size_t i = 0; i < record.parts.size(); ++i)
            record.parts[i] = b3Body_GetTransform(world.bodyId(instance.ragdollHandle, RagdollPart(i)));
        record.contents = physics_->cavities.capture(id);
        physics_->cavities.remove(id);
        world.destroy(instance.ragdollHandle);
        unregisterRagdoll(id);
        instance.removed = true;
        instance.physicsRagdoll = false;
        std::vector<glm::mat4>().swap(instance.ragdollBones);
        markRenderChanged(id);
    }
    return true;
}

void ZombieLayer::activateInteriors(const FloorplanLayer& floors) {
    if (!physics_) return;
    auto& world = physics_->world;
    for (auto it = physics_->dormant.begin(); it != physics_->dormant.end();) {
        if (!floors.resident().count(it->second.building)) { ++it; continue; }
        // Synchronization can retire a body if the cleanup height changed.
        const auto saved = physics_->dormant.extract(it++);
        const auto id = saved.key();
        const auto& record = saved.mapped();
        auto& instance = instances.at(id);
        const auto& asset = assets.at(instance.asset);
        // Recreate the original joint anchors, then restore the solved world
        // transforms. Neither the death nor the severing impulse is replayed.
        physics_->createRig(instance, asset, {});
        const auto handle = instance.ragdollHandle;
        if (instance.severedJoint >= 0)
            world.sever(handle, dismembermentAssets.at(instance.asset).joints.at(instance.severedJoint).part);
        for (std::size_t i = 0; i < record.parts.size(); ++i) {
            const auto& part = record.parts[i];
            b3Body_SetTransform(world.bodyId(handle, RagdollPart(i)), part.p, part.q);
        }
        for (std::size_t i = 0; i < record.parts.size(); ++i)
            b3Body_SetAwake(world.bodyId(handle, RagdollPart(i)), false);
        instance.physicsPoseRevision = 0;
        instance.physicsRagdoll = true;
        instance.removed = false;
        registerRagdoll(id, false);
        synchronizePhysics(id);
        if (instance.removed) continue;
        for (const auto& region : record.contents) {
            const auto& geometry = woundGeometry_.at(instance.asset)[std::size_t(region.region)];
            const auto frame = instance.transform * instance.ragdollBones.at(geometry.bone) * geometry.referenceFrame;
            physics_->cavities.wound(id, asset, geometry, *wounds_.find(id), frame, {}, &region);
        }
    }
}

} // namespace viewer
