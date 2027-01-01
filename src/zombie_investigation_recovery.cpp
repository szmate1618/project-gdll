#include "zombie_investigation_recovery.hpp"
#include "zombie_chase.hpp"
#include "zombie_layer.hpp"
#include "zombie_movement.hpp"

namespace viewer {
namespace {
// A successful abbey entry took over two minutes of impacts at one spot.
// Bound both direct and relayed credit so a stationary line can still clear.
constexpr double stationaryLimit = 240.;

glm::vec2 xz(glm::vec3 p) { return {p.x, p.z}; }

bool investigating(const ZombieBehavior& b) {
    return (b.state == ZombieState::investigating || b.state == ZombieState::houseInvestigating) &&
           b.sight == ZombieSight::none && !b.radioStopDistance && !b.fence.active();
}

void withdraw(ZombieBehavior& b, ZombieInstance& instance, glm::vec2 direction, float seconds,
              const CollisionWorld& world, ZombieCrowd& crowd) {
    const auto start = glm::vec3(instance.restRoot[3]);
    constexpr float speed = 1.2f;
    const auto velocity = direction * (speed * zombieWaterSpeed(start, world, direction));
    const auto step = glm::vec3(velocity.x, 0, velocity.y) * seconds;
    const auto movement = moveZombieBody(start, start + step, world, &crowd, b.zombie,
                                         &b.groundCache, &b.contactCache);
    if (movement.overDrop) stopZombieLocomotion(instance);
    else applyZombieLocomotion(instance, velocity, movement, speed, seconds);
}
} // namespace

void ZombieInvestigationRecovery::struck(double now) {
    if (localSince >= 0 && now - localSince <= stationaryLimit) {
        activeAt = now;
        retreat = {};
    }
}

void trackInvestigation(ZombieBehavior& b, glm::vec3 feet, double now,
                        const ZombieCrowd& crowd, const ZombieBehaviorPool& pool) {
    auto& progress = b.investigation;
    if (!investigating(b)) {
        if (progress.activeAt >= 0) progress = {};
        return;
    }
    // Neither oscillation in a small area nor repeated withdrawals may
    // renew the four-minute allowance, even if the whole queue shuffles.
    const auto here = xz(feet);
    const auto offset = here - progress.areaOrigin;
    if (progress.localSince < 0 || glm::dot(offset, offset) > 3.f * 3.f) {
        progress.areaOrigin = here;
        progress.localSince = now;
    }
    if (now - progress.localSince > stationaryLimit) return;

    // Ignore shuffling in a queue. During a retry, credit progress past
    // the obstruction or a wider detour, never our own 1.5 m withdrawal.
    const float radius = progress.retreat == glm::vec2(0) ? 1.25f : 2.5f;
    const auto delta = here - progress.anchor;
    if (progress.activeAt < 0 || glm::dot(delta, delta) > radius * radius ||
        glm::dot(delta, progress.retreat) < -.55f) {
        progress.anchor = here;
        progress.activeAt = now;
        progress.checkAt = now + 1.;
        progress.retreat = {};
        return;
    }
    const auto inherit = [&](std::size_t id) {
        // Copy the original time, never the time of contact. A cycle of
        // blocked neighbours cannot keep itself alive by pushing.
        const auto* neighbor = pool.find(id);
        if (neighbor && neighbor->investigation.activeAt > progress.activeAt) {
            progress.activeAt = neighbor->investigation.activeAt;
            progress.retreat = {};
        }
    };
    if (const auto* push = crowd.push(b.zombie)) inherit(push->against);
    // Packed bodies can slide against each other or wait without a push.
    // Check the whole contact ring occasionally, only while stationary.
    if (now >= progress.checkAt && now - progress.activeAt >= 1.) {
        progress.checkAt = now + .25;
        crowd.visitContacts(b.zombie, inherit);
    }
}

InvestigationStep recoverInvestigation(ZombieBehavior& b, ZombieInstance& instance,
                                      double now, float seconds, const CollisionWorld& world, ZombieCrowd& crowd) {
    auto& progress = b.investigation;
    if (!progress.stalled(now) || !investigating(b)) return InvestigationStep::proceed;
    // An occupied final spot can clear early. Give a slow line enough
    // time for a stair crossing, a few missed blows or a local reroute.
    const auto here = xz(instance.restRoot[3]);
    const bool starting = progress.retreat == glm::vec2(0);
    const bool nearby = glm::distance(starting ? here : progress.anchor, xz(b.target)) < 1.f;
    const float variation = float((b.zombie * 73u) % 101u) * .01f;
    const double elapsed = now - progress.activeAt - ((nearby ? 7. : 20.) + 4. * variation);
    if (elapsed < 0) return InvestigationStep::proceed;
    if (starting) {
        progress.anchor = here;
        const auto away = here - xz(b.target);
        progress.retreat = glm::length(away) > .01f ? glm::normalize(away) : -xz(instance.restRoot[2]);
    }
    // Back away at walking speed, allowing time for neighbours to yield.
    // Retry a distant route once, then leave the blocked spot clear.
    const auto back = progress.retreat;
    constexpr double withdrawSeconds = 3.5;
    const double retryEnd = nearby ? 0. : withdrawSeconds + 20.;
    if (elapsed >= withdrawSeconds && elapsed < retryEnd) return InvestigationStep::proceed;
    if (elapsed < retryEnd + withdrawSeconds) {
        const auto move = back * 1.5f - (here - progress.anchor);
        if (glm::length(move) > .05f) withdraw(b, instance, glm::normalize(move), seconds, world, crowd);
        else stopZombieLocomotion(instance);
    } else {
        const double scan = (elapsed - retryEnd - withdrawSeconds) / (3. + 2. * variation);
        if (scan >= 1.) return InvestigationStep::finished;
        const float side = scan < .25 ? -1.f : scan < .75 ? 1.f : 0.f;
        turnZombieToward(instance, -back + glm::vec2(back.y, -back.x) * (1.7f * side), seconds);
    }
    return InvestigationStep::recovering;
}
} // namespace viewer
