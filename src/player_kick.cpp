#include "player_kick.hpp"
#include "melee_strain.hpp"
#include "collision_world.hpp"
#include "fps_controller.hpp"
#include "zombie_layer.hpp"
#include "zombie_melee_query.hpp"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace viewer {
namespace {
bool supported(const FPSState& p) {
    return p.grounded && p.stance == PlayerStance::Standing && p.posture < .15f &&
           !p.vault && !p.water.swimming;
}

// A sole-sized sweep from the raised knee to full extension. Check both the
// leg path and visibility, so a railing or door can stop an otherwise valid hit.
std::optional<ZombieMeleeContact> kickTarget(ZombieLayer& zombies, const CollisionWorld& scene,
        glm::vec3 feet, glm::vec3 forward, glm::vec3 across, double animationSeconds) {
    std::vector<std::size_t> ids;
    zombies.queryLivingNear(feet, 1.65f, ids);
    ids.erase(std::remove_if(ids.begin(), ids.end(), [&](std::size_t id) {
        const auto d = glm::vec3(zombies.instances[id].restRoot[3]) - feet;
        const float distance = glm::length(glm::vec2(d.x, d.z));
        return distance < .001f || distance > 1.35f || glm::dot(d, forward) < .7f * distance ||
               std::abs(glm::dot(d, across)) > .55f ||
               !scene.clearShot(feet + glm::vec3(0,1,0), feet + d + glm::vec3(0,1,0));
    }), ids.end());
    if (ids.empty()) return {};

    const glm::vec3 up(0, 1, 0);
    const auto origin = feet + up;
    const auto pad = .11f * across, toe = .14f * up;
    const glm::vec3 sole[] = {-pad - toe, pad - toe, pad + toe, -pad + toe};
    const auto sweep = meleeSweep(sole, 4,
        glm::translate(glm::mat4(1), origin + .20f * forward - .12f * up),
        glm::translate(glm::mat4(1), origin + 1.02f * forward + .08f * up));
    const ZombieMeleeQuery query(&zombies, ids, animationSeconds);
    std::optional<ZombieMeleeContact> nearest;
    for (const auto& contact : query.cast(sweep, false)) {
        if (!contact.body || (nearest && contact.hit.fraction >= nearest->hit.fraction)) continue;
        if (scene.clearShot(origin, contact.hit.point) && scene.lineOfSight(feet + 1.6f * up, contact.hit.point))
            nearest = contact;
    }
    return nearest;
}
} // namespace

KickProfile kickProfile(const FPSState& player) {
    // The movement checkpoint already includes pain tolerance and weakness.
    const auto& legs = player.injuryMovement;
    const bool right = legs.legPenalty(true) <= legs.legPenalty(false);
    const float striking = legs.legPenalty(right), support = legs.legPenalty(!right);
    const float strength = player.attributes.lowerBodyMuscleMass();
    const float power = std::max(.25f, 1 + .55f * (strength - 1) - .55f * striking - .30f * support);
    const float cost = .085f * (1 + .30f * striking + .50f * support);
    return {right, cost, .20f * power, 1.5f * power};
}

const char* kickPrompt(const FPSState& player, bool coolingDown) {
    if (!supported(player)) return "Stand on solid ground to kick";
    if (coolingDown) return "Recovering from kick";
    if (player.exertion.stamina < kickProfile(player).stamina) return "Low stamina / Kicking adds strain";
    return "Left click to kick a zombie back";
}

bool PlayerKick::begin(const FPSState& player, double now) {
    if (!supported(player) || !std::isfinite(now) || pose(now).active()) return false;
    const auto profile = kickProfile(player);
    const MeleeStrain fatigue(player.exertion.strain,std::uint32_t(std::uint64_t(std::abs(now)*1000)));
    profile_ = profile;
    profile_.damage *= fatigue.power;
    profile_.pushMeters *= fatigue.power;
    yawError_ = fatigue.yaw;
    started_ = now;
    resolved_ = false;
    return true;
}

KickPose PlayerKick::pose(double now) const {
    if (!started_) return {};
    const KickPose current{float(now - *started_), profile_.right};
    return current.active() ? current : KickPose{};
}

std::optional<KickContact> PlayerKick::update(double now, const FPSState& player, const CollisionWorld& scene,
        ZombieLayer* zombies, double animationSeconds, std::uint32_t attacker) {
    if (!started_) return {};
    const auto current = pose(now);
    if (!current.active() || !supported(player)) { cancel(); return {}; }
    if (resolved_ || current.elapsed < kickImpactSeconds) return {};
    resolved_ = true;
    const float yaw = glm::radians(player.bodyYawDegrees)+yawError_;
    const glm::vec3 forward(std::cos(yaw), 0, std::sin(yaw));
    const glm::vec3 across(-forward.z, 0, forward.x);
    if (zombies) {
        const auto target = kickTarget(*zombies, scene, player.feet, forward, across, animationSeconds);
        if (target && zombies->applyBluntHit(*target->body, target->hit.point, forward, profile_.damage,
                                             animationSeconds, scene)) {
            const auto id = target->id;
            if (!zombies->instances[id].ragdoll) {
                const auto away = (glm::vec3(zombies->instances[id].restRoot[3]) - player.feet) * glm::vec3(1,0,1);
                const auto push = glm::normalize(away) * profile_.pushMeters;
                zombies->meleeHit(id, push * 10.f, target->hit.point, animationSeconds, attacker, push);
            }
            ++hits_;
            return KickContact{target->hit.point, true};
        }
    }
    return KickContact{player.feet + forward + glm::vec3(0,1,0), false};
}
} // namespace viewer
