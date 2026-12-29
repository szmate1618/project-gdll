#include "zombie_layer_physics.hpp"
#include "blunt_damage.hpp"
#include "zombie_animation.hpp"
#include "zombie_animation_blend.hpp"
#include "zombie_movement.hpp"
#include "zombie_navigation.hpp"
#include "zombie_ragdoll_pose.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
constexpr float resistSeconds = .35f;
constexpr float minimumDownSeconds = 3.f;
constexpr float riseSeconds = 1.5f, holdSeconds = .5f;

bool finite(glm::vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

} // namespace

void ZombieMomentum::add(glm::vec3 feet, const ZombieImpact& impact) {
    const auto moment = glm::cross(impact.point - feet, impact.impulse);
    // Y is up. Spin around the vertical axis does not tip the body.
    linear += glm::vec2(impact.impulse.x, impact.impulse.z);
    angular += glm::vec2(moment.x, moment.z);
}

void ZombieMomentum::decay(float seconds) {
    const float retained = std::exp(-seconds / .15f);
    linear *= retained;
    angular *= retained;
}

float ZombieMomentum::severity() const {
    // Two ways to lose footing: slide the base (N s) or overturn it (N m s).
    // Taking the maximum avoids counting the same blow twice.
    return std::max(glm::length(linear) / 100.f, glm::length(angular) / 60.f);
}

float ZombieMomentum::resistance() const {
    return .8f * std::clamp(2.f - severity(), 0.f, 1.f);
}

glm::vec3 ZombieLayer::livingPosition(std::size_t id) const {
    const auto& z = instances.at(id);
    if (z.downed()) {
        if (z.physicsRagdoll && physics_) return physics_->world.pelvisPosition(z.ragdollHandle);
        // Replicas have the solved palette instead of local physics bodies.
        const auto& asset = assets.at(z.asset);
        const auto bone = std::size_t(asset.ragdollBones[std::size_t(RagdollPart::pelvis)]);
        if (z.activeRagdoll && bone < z.ragdollBones.size())
            return glm::vec3(z.transform * z.ragdollBones[bone] * asset.skeleton[bone].referenceWorld[3]);
        return glm::vec3(zombieContactRoot(z) * glm::vec4(0,.9f,0,1));
    }
    return glm::vec3(z.restRoot[3]);
}

std::array<ZombieRagdollWorld::Capsule, ragdollPartCount> ZombieLayer::downedCapsules(std::size_t id) const {
    const auto& z = instances.at(id);
    if (!z.downed() || !z.physicsRagdoll || !physics_) return {};
    return physics_->world.corpseCapsules(z.ragdollHandle);
}

bool ZombieLayer::applyImpact(std::size_t id, const ZombieImpact& impact, double seconds) {
    return resolveImpact(id, impact, seconds, 1.f);
}

bool ZombieLayer::resolveImpact(std::size_t id, const ZombieImpact& impact, double seconds, float balanceThreshold) {
    if (id >= instances.size() || !finite(impact.impulse) || !finite(impact.point) ||
        !finite(impact.solvedImpulse) || !std::isfinite(seconds)) return false;
    auto& z = instances[id];
    if (z.removed || z.ragdoll || z.asset >= assets.size() ||
        (z.activeRagdoll && (!z.physicsRagdoll || !physics_))) return false;

    ZombieMomentum balance;
    glm::vec3 pivot(z.restRoot[3]);
    if (physics_) {
        const auto previous = physics_->impacts.find(id);
        if (previous != physics_->impacts.end()) balance = previous->second;
        if (z.downed()) {
            const auto& rig = physics_->livingRigs.at(id);
            pivot = rig.recovery ? glm::vec3(rig.recovery->root[3]) : livingPosition(id);
        }
    }
    balance.add(pivot, impact);
    const float severity = balance.severity();
    if (!std::isfinite(severity)) return false;
    if (!impact.sustained) {
        if (severity > 0) {
            if (!physics_) physics_ = std::make_unique<Physics>();
            physics_->impacts[id] = balance;
        } else if (physics_) physics_->impacts.erase(id);
    }
    const bool hard = severity >= balanceThreshold;
    if (!hard && !z.downed()) return false;
    ensureSpatialIndex();
    const bool start = !z.downed() || (hard && z.fallPhase == ZombieFallPhase::rising);
    if (start) {
        if (!z.activeRagdoll) z.activationPose = sampleZombiePose(assets[z.asset], z, seconds);
        startLivingPose(id);
        auto& rig = physics_->livingRigs.at(id);
        rig = {};
        rig.resistance = balance.resistance();
        z.fallPhase = ZombieFallPhase::falling;
        z.falling = false; // Box3D takes over ordinary ledge flight as well.
        if (z.locomotionVelocity != glm::vec3(0))
            for (std::size_t part = 0; part < ragdollPartCount; ++part)
                physics_->world.addLinearVelocity(z.ragdollHandle, static_cast<RagdollPart>(part), z.locomotionVelocity);
        interruptForStagger(id, impact.attacker, impact.impulse);
        if (navigation_) navigation_->reset(id);
        const auto route = std::lower_bound(scenarioRoutes_.begin(), scenarioRoutes_.end(), id,
            [](const auto& entry, std::size_t key) { return entry.first < key; });
        if (route != scenarioRoutes_.end() && route->first == id) {
            route->second.travel = {};
            route->second.groundCache = {};
            route->second.contactCache = {};
        }
        updateSpatialMembership(id);
    }

    auto& rig = physics_->livingRigs.at(id);
    if (!rig.recovery) {
        rig.quietSeconds = 0;
        if (hard) {
            const float remaining = std::max(0.f, 1.f - rig.fallenSeconds / resistSeconds);
            rig.resistance = std::min(rig.resistance * remaining, balance.resistance());
            physics_->world.resistFall(z.ragdollHandle, rig.resistance);
            rig.fallenSeconds = 0;
            z.fallPhase = ZombieFallPhase::falling;
        }
    }
    physics_->world.applyBodyImpact(z.ragdollHandle, impact.impulse - impact.solvedImpulse, impact.point);
    return true;
}

void ZombieLayer::punchHit(std::size_t id, const ZombieImpact& impact, float energyJoules, double seconds) {
    if (id >= instances.size() || !finite(impact.impulse) || !finite(impact.point) ||
        !finite(impact.solvedImpulse) || !std::isfinite(seconds)) return;
    const auto& z = instances[id];
    if (z.removed || z.ragdoll || z.asset >= assets.size()) return;
    const auto damage = meleeDamageFromEnergy(energyJoules, MeleeSurface::Blunt, 0);
    if (damage > 0) {
        // The solver can combine multiple arm surfaces. It reports no
        // authoritative wound region, so use ordinary unlocalized damage.
        if (damage_.hit(id, damage) == 0) {
            const auto velocity = (impact.impulse - impact.solvedImpulse) / float(bluntTargetEffectiveMassKg);
            activateRagdoll(id, sampleZombiePose(assets[z.asset], z, seconds), velocity, seconds);
            return;
        }
        if (glm::length(impact.impulse) > 1e-6f) reactToDamage(id, glm::normalize(impact.impulse));
    }
    meleeHit(id, impact.impulse, impact.point, seconds, impact.attacker.value_or(0), {}, impact.solvedImpulse);
}

bool ZombieLayer::meleeHit(std::size_t id, glm::vec3 impulse, glm::vec3 point, double seconds,
                           std::uint32_t attacker, glm::vec3 pushMeters, glm::vec3 solvedImpulse) {
    if (!finite(impulse) || !finite(point) || !finite(pushMeters) || !finite(solvedImpulse) ||
        !std::isfinite(seconds) || id >= instances.size()) return false;
    auto& z = instances[id];
    if (z.removed || z.ragdoll || z.asset >= assets.size() ||
        (z.activeRagdoll && (!z.physicsRagdoll || !physics_))) return false;
    // A close strike can break balance sooner than a sustained world
    // contact. Keep the actual impulse for the solver and accumulation.
    if (resolveImpact(id, {impulse, point, solvedImpulse, attacker}, seconds, .65f)) return true;
    const float momentum = glm::length(impulse);
    if (momentum < 2.5f) return false; // A graze can hurt without interrupting an attack.

    ensureSpatialIndex();
    if (!z.staggered()) {
        if (!z.activeRagdoll) z.activationPose = sampleZombiePose(assets[z.asset], z, seconds);
        startLivingPose(id);
        physics_->world.holdPose(z.ragdollHandle);
    }
    auto& rig = physics_->livingRigs.at(id);
    rig.remaining = std::max(rig.remaining, std::clamp(.19f + .03f * momentum, .25f, .7f));
    if (pushMeters == glm::vec3(0)) {
        const auto horizontal = impulse * glm::vec3(1,0,1);
        const float lateral = glm::length(horizontal);
        if (lateral > 15.f)
            pushMeters = horizontal * (std::min(.75f, .055f * (lateral - 15.f)) / lateral);
    }
    if (pushMeters != glm::vec3(0)) {
        rig.pushMeters = pushMeters;
        rig.pushRemaining = Physics::LivingRig::pushSeconds;
    }
    interruptForStagger(id, attacker, impulse);
    physics_->world.applyBodyImpact(z.ragdollHandle, impulse - solvedImpulse, point);
    return true;
}

bool ZombieLayer::canStand(std::size_t id, glm::vec3 feet) const {
    constexpr float radius = ZombieCrowd::bodyRadius, height = ZombieCrowd::bodyHeight;
    const auto overlaps = [&](glm::vec3 p, float r, float h) {
        const glm::vec2 offset(feet.x - p.x, feet.z - p.z);
        return p.y < feet.y + height && p.y + h > feet.y && glm::dot(offset, offset) < (r + radius) * (r + radius);
    };
    for (const auto& player : collisionPlayers_)
        if (overlaps(player.feet, player.radius, player.height)) return false;
    // A rising neighbor reserves its destination before rejoining the crowd.
    std::vector<std::size_t> nearby;
    spatialIndex_.query(feet, 2 * radius + 1.f, nearby);
    for (const auto other : nearby) {
        if (other == id) continue;
        const auto& z = instances[other];
        if (!z.downed()) {
            if (overlaps(glm::vec3(z.restRoot[3]), radius, height)) return false;
        } else if (z.fallPhase == ZombieFallPhase::rising) {
            const auto& plan = physics_->livingRigs.at(other).recovery;
            if (overlaps(glm::vec3(plan->root[3]), radius, height)) return false;
        }
    }
    return true;
}

void ZombieLayer::advanceKnockdown(std::size_t id, float seconds, const CollisionWorld& world, double animationSeconds) {
    auto& rig = physics_->livingRigs.at(id);
    auto& z = instances[id];
    const auto& asset = assets[z.asset];
    auto& bodies = physics_->world;
    const auto handle = z.ragdollHandle;
    if (!rig.recovery) {
        rig.fallenSeconds += seconds;
        if (rig.resistance > 0) {
            const float fraction = std::max(0.f, 1.f - rig.fallenSeconds / resistSeconds);
            bodies.resistFall(handle, rig.resistance * fraction);
            if (fraction == 0) rig.resistance = 0;
        }
        rig.quietSeconds = bodies.settled(handle) ? rig.quietSeconds + seconds : 0;
        z.fallPhase = rig.quietSeconds >= .2f ? ZombieFallPhase::down : ZombieFallPhase::falling;
        rig.retrySeconds -= seconds;
        if (rig.fallenSeconds < minimumDownSeconds || z.fallPhase != ZombieFallPhase::down || rig.retrySeconds > 0)
            return;
        rig.retrySeconds = .2f;
        const auto feet = zombieStandingFeet(bodies.pelvisPosition(handle), world);
        if (!feet || !canStand(id, *feet)) return;

        auto plan = std::make_unique<Physics::Recovery>();
        plan->root = z.restRoot;
        plan->root[3] = glm::vec4(*feet, 1);
        plan->transform = plan->root * (glm::inverse(z.restRoot) * z.restTransform);
        // Keep the activation frame fixed for skinning. Rebase the solved
        // skeleton into the destination frame only for the drive targets.
        plan->from = sampleZombiePose(asset, z, animationSeconds);
        const auto rebase = glm::inverse(plan->transform) * z.transform;
        for (auto& bone : plan->from) bone = rebase * bone;
        plan->to = sampleAnimatedPose(asset, animationSeconds + riseSeconds + holdSeconds, z.phase);
        rig.recovery = std::move(plan);
        z.fallPhase = ZombieFallPhase::rising;
    } else {
        const auto destination = glm::vec3(rig.recovery->root[3]);
        const auto feet = zombieStandingFeet(destination + glm::vec3(0, .15f, 0), world);
        if (!feet || std::abs(feet->y - destination.y) > .02f || !canStand(id, destination)) {
            bodies.releasePose(handle);
            rig.recovery.reset();
            rig.quietSeconds = 0;
            rig.retrySeconds = .2f;
            z.fallPhase = ZombieFallPhase::falling;
            return;
        }
    }

    auto& plan = *rig.recovery;
    if (plan.elapsed + 1e-5f >= riseSeconds + holdSeconds) {
        z.chaseNormalization = glm::inverse(z.restRoot) * z.restTransform;
        z.restRoot = plan.root;
        z.restTransform = plan.transform;
        stopLivingRig(id);
        return;
    }
    plan.elapsed += seconds;
    ZombieInstance target;
    target.restTransform = plan.transform;
    target.activationPose = blendZombiePose(asset, plan.from, plan.to, glm::smoothstep(0.f, riseSeconds, plan.elapsed));
    RagdollPose reference, desired;
    if (makeZombieRagdollPoses(target, asset, reference, desired))
        bodies.driveRecovery(handle, desired, seconds, plan.root[3].y);
}
} // namespace viewer
