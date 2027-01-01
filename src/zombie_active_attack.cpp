#include "zombie_layer_physics.hpp"
#include "zombie_ragdoll_pose.hpp"
#include "zombie_melee_attack.hpp"
#include "zombie_animation_blend.hpp"
#include "physics_scene.hpp"
#include "door_layer.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
void aimSwing(RagdollPose& pose, const ZombieInstance& instance, float pitch, float phase) {
    // Ease in before contact and return to the clip during recovery. The
    // lateral axis is in world space, just like the spring target frames.
    const float weight = glm::smoothstep(0.f, .25f, phase) * (1.f - glm::smoothstep(.55f, .9f, phase));
    if (pitch == 0 || weight == 0) return;
    using Part = RagdollPart;
    const auto axis = glm::vec3(instance.restRoot[0]);
    const auto lean = glm::rotate(glm::mat4(1), pitch * weight * .45f, axis);
    const auto swipe = glm::rotate(glm::mat4(1), pitch * weight, axis);
    const bool right = instance.attackClip == 2;
    // Only the upper-body rotations drive the springs. Rotate each forearm
    // with its upper arm to preserve the clip's elbow motion.
    const auto rotate = [&](Part part, const glm::mat4& rotation) {
        auto& frame = pose.bones[static_cast<std::size_t>(part)];
        for (int i = 0; i < 3; ++i) frame[i] = rotation * frame[i];
    };
    rotate(Part::torso, lean);
    rotate(Part::head, lean);
    rotate(Part::upperArmLeft, right ? lean : swipe);
    rotate(Part::lowerArmLeft, right ? lean : swipe);
    rotate(Part::upperArmRight, right ? swipe : lean);
    rotate(Part::lowerArmRight, right ? swipe : lean);
}
} // namespace

void ZombieLayer::startLivingPose(std::size_t id) {
    auto& instance = instances.at(id);
    if (instance.attackRevision == std::numeric_limits<std::uint32_t>::max())
        throw std::overflow_error("Zombie living pose revision exhausted");
    if (!physics_) physics_ = std::make_unique<Physics>();
    const auto& asset = assets.at(instance.asset);
    if (instance.activeRagdoll) {
        // Interrupt a swing on the same bodies, retaining the solved deflection.
        // Give the stagger a new revision so late swing poses cannot replace it.
        physics_->world.releasePose(instance.ragdollHandle);
    } else {
        physics_->createRig(instance, asset, {});
        try { physics_->livingRigs.try_emplace(id); }
        catch (...) { physics_->world.destroy(instance.ragdollHandle); throw; }
    }
    instance.activeRagdoll = instance.physicsRagdoll = true;
    instance.ragdollSleeping = false;
    instance.displayedAnimationFrame = -1;
    publishAnimationBlend(id, {});
    ++instance.attackRevision;
    updateZombieRagdollSkin(instance, asset, physics_->world);
    instance.physicsPoseRevision = physics_->world.poseRevision(instance.ragdollHandle);
    ++instance.ragdollPoseVersion;
    updateSpatialMembership(id);
    markRenderChanged(id);
}

void ZombieLayer::advanceStaggers(float seconds, const CollisionWorld& world, double animationSeconds) {
    if (!physics_) return;
    for (auto it = physics_->impacts.begin(); it != physics_->impacts.end();) {
        it->second.decay(seconds);
        if (it->second.severity() < .001f) it = physics_->impacts.erase(it);
        else ++it;
    }
    // Only the simulation advances recovery, even with no observers or AI disabled.
    auto it = physics_->livingRigs.begin();
    while (it != physics_->livingRigs.end()) {
        auto& [id, rig] = *it++;
        if (instances.at(id).downed()) {
            advanceKnockdown(id, seconds, world, animationSeconds);
            continue;
        }
        if (rig.remaining <= 0) continue;
        if (rig.pushRemaining > 0) {
            // Integrate a linearly decelerating shove. Consume blocked travel
            // too, so opening a door later cannot release stored momentum.
            const float before = rig.pushRemaining / Physics::LivingRig::pushSeconds;
            rig.pushRemaining = std::max(0.f, rig.pushRemaining - seconds);
            const float after = rig.pushRemaining / Physics::LivingRig::pushSeconds;
            pushLiving(id, rig.pushMeters * (before * before - after * after), world);
        }
        rig.remaining -= seconds;
        if (rig.remaining <= 1e-6f) stopLivingRig(id);
    }
}

void ZombieLayer::updateActiveAttacks(float seconds) {
    if (physics_) {
        // Cancellations, disconnected targets and normal clip completion all
        // release their rig before the next shared solve.
        auto it = physics_->livingRigs.begin();
        while (it != physics_->livingRigs.end()) {
            const auto& [id, rig] = *it++;
            const auto& instance = instances.at(id);
            if (instance.removed || instance.ragdoll || (!instance.attackClip && !instance.downed() && rig.remaining == 0))
                stopLivingRig(id);
        }
    }
    for (const auto& behavior : behaviors.entries()) {
        const auto id = behavior.zombie;
        auto& instance = instances.at(id);
        if (instance.removed || instance.ragdoll || !instance.attackClip) continue;
        const auto& asset = assets.at(instance.asset);
        const auto& clip = instance.attackClip == 1 ? asset.attackLeftClip : asset.attackRightClip;
        if (!clip || !hasZombieMeleeAttack(asset)) continue;
        ZombieInstance target;
        target.restTransform = instance.restTransform;
        target.activationPose = sampleAnimatedPose(asset, instance.attackSeconds, 0, &*clip);
        if (!instance.activationPose.empty() && instance.attackSeconds < zombieAnimationBlendSeconds)
            target.activationPose = blendZombiePose(asset, instance.activationPose, target.activationPose,
                zombieAnimationBlendWeight(float(instance.attackSeconds)));
        RagdollPose reference, desired;
        if (!makeZombieRagdollPoses(target, asset, reference, desired)) continue;
        aimSwing(desired, instance, behavior.lunge.swingPitch, float(instance.attackSeconds / clip->duration));
        if (!instance.activeRagdoll) {
            // Start from the displayed locomotion pose (or simulation pose on
            // a headless server), then ease the drive target into the windup.
            if (instance.activationPose.empty()) instance.activationPose = sampleAnimatedPose(asset, 0, 0, &*clip);
            startLivingPose(id);
        }
        physics_->world.drivePose(instance.ragdollHandle, desired, seconds, behavior.lunge.targetsWindow);
    }
}

void ZombieLayer::stopLivingRig(std::size_t id) {
    if (!physics_ || !physics_->livingRigs.erase(id)) return;
    auto& instance = instances.at(id);
    physics_->world.destroy(instance.ragdollHandle);
    instance.fallPhase = ZombieFallPhase::upright;
    instance.activeRagdoll = instance.physicsRagdoll = false;
    instance.ragdollSleeping = false;
    instance.transform = instance.restTransform;
    instance.activationPose.clear();
    instance.ragdollBones.clear();
    instance.displayedAnimationFrame = -1;
    markRenderChanged(id);
    updateSpatialMembership(id);
}

void ZombieLayer::prepareAttackPhysics(PhysicsScene& scene, DoorLayer* doors) {
    if (!physics_) return;
    for (const auto& [id, rig] : physics_->livingRigs) {
        physics_->world.prepareScenePhysics(instances.at(id).ragdollHandle, scene);
        const auto feet = livingPosition(id);
        if (doors && instances[id].downed()) doors->activateNear(feet);
        else if (doors && instances[id].attackClip) doors->activateNear(feet, 3.f);
        // Supported rigs cannot travel away from their root. Include floor
        // height even while both authored hands are above a flat scene's AABB.
        scene.ensureNear(feet - glm::vec3(3), feet + glm::vec3(3));
    }
}

std::optional<std::size_t> ZombieLayer::activeAttackOwner(b3BodyId body) const {
    if (physics_)
        for (const auto& [id, rig] : physics_->livingRigs)
            if (instances.at(id).attackClip && physics_->world.ownsBody(instances.at(id).ragdollHandle, body)) return id;
    return std::nullopt;
}
} // namespace viewer
