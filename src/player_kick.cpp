#include "player_kick.hpp"
#include "melee_strain.hpp"
#include "player_attributes.hpp"
#include "player_body_ik.hpp"
#include "collision_world.hpp"
#include "fps_controller.hpp"
#include "zombie_layer.hpp"
#include "zombie_melee_query.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
bool supported(const FPSState& p) {
    return p.grounded && p.stance == PlayerStance::Standing && p.posture < .15f &&
           !p.vault && !p.water.swimming;
}

// Camera pitch is positive up. Leave a useful band around a standing
// player's view of a stomach at kicking distance.
float kickHeight(float pitch) {
    return glm::smoothstep(-25.f, -5.f, pitch) - glm::smoothstep(40.f, 75.f, -pitch);
}

struct Strike {
    ZombieMeleeContact target;
    glm::vec3 travel;
};

std::optional<Strike> kickTarget(ZombieLayer& zombies, const CollisionWorld& scene,
        glm::vec3 feet, glm::vec3 forward, float height, const std::vector<PlayerFootPose>& path, double animationSeconds) {
    const glm::vec3 up(0, 1, 0), across(-forward.z, 0, forward.x);
    const auto origin = feet + up;
    std::vector<std::size_t> ids;
    zombies.queryLivingNear(feet, 2.7f, ids);
    ids.erase(std::remove_if(ids.begin(), ids.end(), [&](std::size_t id) {
        // A fallen limb can be in reach with the pelvis outside the
        // standing cone. The actual boot sweep still decides contact.
        if (zombies.instances[id].downed()) return false;
        const auto d = glm::vec3(zombies.instances[id].restRoot[3]) - feet;
        if (glm::length(d) > 1.65f) return true;
        const float distance = glm::length(glm::vec2(d.x, d.z));
        // Only the original push needs room at waist height. A raised
        // boot can clear a low barrier, so check the path to its contact.
        return distance < .001f || distance > 1.35f || glm::dot(d, forward) < .7f * distance ||
               std::abs(glm::dot(d, across)) > .55f || (height == 0 && !scene.clearShot(origin, origin + d));
    }), ids.end());
    // Pose targets only once. Time orders the short sweeps, then fraction
    // orders contacts within a sweep. Never hit on the lift or the recoil.
    ZombieMeleeQuery query(&zombies, ids, animationSeconds, ZombieBodySurface::WithWounds);
    if (height < 0) query.includeCorpses(feet, 1.35f);
    if (query.empty()) return {};
    // Snap with the ball of the foot. Gradually include the heel again
    // as the strike blends back into a full-sole push or stomp.
    auto sole = playerSoleCorners;
    for (auto& corner : sole)
        if (corner.z < 0) corner.z = glm::mix(corner.z, .13f, std::max(height, 0.f));
    auto previous = playerRig::soleFrame(path.front());
    for (std::size_t i = 1; i < path.size(); ++i) {
        const auto next = playerRig::soleFrame(path[i]);
        const auto sweep = meleeSweep(sole.data(), sole.size(), previous, next);
        std::optional<ZombieMeleeContact> nearest;
        for (const auto& contact : query.cast(sweep, false)) {
            if (contact.joint >= 0 || (nearest && contact.hit.fraction >= nearest->hit.fraction)) continue;
            if (scene.clearShot(origin, contact.hit.point) && scene.lineOfSight(feet + 1.6f * up, contact.hit.point))
                nearest = contact;
        }
        // A railing can cross the arc even when the end position is clear.
        const float fraction = nearest ? nearest->hit.fraction : 1.f;
        for (int j = 0; j < sweep.count; ++j)
            if (!scene.clearShot(sweep.from[j], glm::mix(sweep.from[j], sweep.to[j], fraction))) return {};
        if (nearest) {
            const auto travel = (sweep.to[0] - sweep.from[0]) + (sweep.to[2] - sweep.from[2]);
            return Strike{*nearest, travel};
        }
        previous = next;
    }
    return {};
}

bool applyStrike(ZombieLayer& zombies, const Strike& strike, const KickProfile& profile,
        glm::vec3 feet, glm::vec3 forward, float weight, double seconds, const CollisionWorld& scene, std::uint32_t attacker) {
    const auto& target = strike.target;
    const auto point = target.hit.point;
    const auto travel = glm::length(strike.travel) > .0001f ? glm::normalize(strike.travel) : forward;
    const auto impulse = travel * (weight * 6.f * profile.pushMeters);
    if (target.corpsePart) {
        zombies.applyRagdollImpulse(target.id, *target.corpsePart, impulse);
        return true;
    }

    const auto direction = glm::mix(forward, travel, weight);
    if (!zombies.applyBluntHit(*target.body, point, direction, profile.damage, seconds, scene)) return false;
    const auto& instance = zombies.instances[target.id];
    if (!instance.ragdoll) {
        const auto away = (zombies.livingPosition(target.id) - feet) * glm::vec3(1,0,1);
        const auto push = (glm::length(away) > .001f ? glm::normalize(away) : forward) *
            profile.pushMeters * (1 - weight);
        zombies.meleeHit(target.id, push * 10.f + impulse, point, seconds, attacker, push);
    }
    return true;
}
} // namespace

KickProfile kickProfile(const FPSState& player) {
    // The movement checkpoint already includes pain tolerance and weakness.
    const auto& legs = player.injuryMovement;
    const bool right = legs.legPenalty(true) <= legs.legPenalty(false);
    const float striking = legs.legPenalty(right), support = legs.legPenalty(!right);
    const float muscle = player.attributes.lowerBodyMuscleMass();
    const float condition = std::max(.25f, 1 - .55f * striking - .30f * support);
    const float cost = .08f * (1 + .30f * striking + .50f * support);
    // Damage tracks work. The push covers a fixed time and also drives the
    // physical impulse, so its distance tracks speed.
    return {right, cost, .14f * muscleWorkMultiplier(muscle) * condition,
            1.25f * muscleSpeedMultiplier(muscle) * condition};
}

const char* kickPrompt(const FPSState& player, bool coolingDown) {
    if (!supported(player)) return "Stand on solid ground to kick";
    if (coolingDown) return "Recovering from kick";
    if (player.exertion.stamina < kickProfile(player).stamina) return "Low stamina / Kicking adds strain";
    return "Left click to kick  |  Aim high to snap, at the waist to push, down to stomp";
}

bool PlayerKick::begin(const FPSState& player, double now, float pitch, const PlayerGaits& clips, PlayerGround ground) {
    if (!supported(player) || !std::isfinite(now) || !std::isfinite(pitch) ||
        !std::isfinite(player.bodyYawDegrees) || pose(now).active()) return false;
    const MeleeStrain fatigue(player.exertion,std::uint32_t(std::uint64_t(std::abs(now)*1000)));
    profile_ = kickProfile(player);
    profile_.damage *= fatigue.speed * fatigue.speed;
    profile_.pushMeters *= fatigue.speed;
    strike_ = {0, profile_.right, kickHeight(pitch), std::remainder(player.bodyYawDegrees + glm::degrees(fatigue.yaw), 360.f)};
    motion_ = std::make_unique<PlayerLocomotion>(clips);
    motion_->reset(player, ground);
    previousFeet_ = player.feet;
    previousTime_ = 0;
    path_.clear();
    started_ = now;
    return true;
}

KickPose PlayerKick::pose(double now) const {
    if (!started_) return {};
    const auto current = strike_.advanced(now - *started_);
    return current.active() ? current : KickPose{};
}

void PlayerKick::trace(const FPSState& player, PlayerGround ground, float elapsed) {
    if (elapsed <= previousTime_) return;
    // The authority has its own gait, independent of display rate and camera
    // visibility. The shin must clear the lower body before a snap strikes.
    // A stomp strikes throughout the descent. Subdivide even a skipped tick.
    const float drive = .21f + .02f * std::max(0.f, strike_.height) + .04f * std::min(0.f, strike_.height);
    constexpr int steps = 20;
    auto movement = player;
    float time = previousTime_;
    const auto advance = [&](float t) {
        movement.feet = glm::mix(previousFeet_, player.feet, (t - previousTime_) / (elapsed - previousTime_));
        motion_->update(t - time, movement, ground);
        time = t;
    };
    while (path_.size() <= steps) {
        const float t = glm::mix(drive, kickImpactSeconds, float(path_.size()) / steps);
        if (t > elapsed) break;
        advance(t);
        auto body = motion_->pose();
        playerRig::applyKick(body, strike_.advanced(t), ground);
        path_.push_back(body.legs[strike_.right].foot);
    }
    if (time < elapsed && elapsed < kickImpactSeconds) advance(elapsed);
    previousFeet_ = player.feet;
    previousTime_ = elapsed;
}

std::optional<KickContact> PlayerKick::update(double now, const FPSState& player, PlayerGround ground,
        ZombieLayer* zombies, double animationSeconds, std::uint32_t attacker) {
    if (!started_) return {};
    const auto current = pose(now);
    if (!current.active() || !supported(player)) { cancel(); return {}; }
    if (!motion_) return {};
    trace(player, ground, current.elapsed);
    if (current.elapsed < kickImpactSeconds) return {};
    motion_.reset();

    const float yaw = glm::radians(strike_.yawDegrees);
    const glm::vec3 forward(std::cos(yaw), 0, std::sin(yaw));
    if (zombies) {
        const auto contact = kickTarget(*zombies, ground.world, player.feet, forward, strike_.height, path_, animationSeconds);
        if (contact && applyStrike(*zombies, *contact, profile_, player.feet, forward, std::abs(strike_.height),
                                   animationSeconds, ground.world, attacker)) {
            ++hits_;
            return KickContact{contact->target.hit.point, true};
        }
    }
    return KickContact{path_.back().sole, false};
}
} // namespace viewer
