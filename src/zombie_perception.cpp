#include "zombie_perception.hpp"
#include "zombie_layer.hpp"
#include "player_rig.hpp"
#include "zombie_trace.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace viewer {
namespace {
double nextSlot(double now, double period, std::size_t zombie) {
    // Stable across dense-pool swap removals. Hash IDs to spread scheduled work.
    auto seed = static_cast<std::uint32_t>(zombie);
    seed ^= seed >> 16;
    seed *= 0x7feb352du;
    seed ^= seed >> 15;
    seed *= 0x846ca68bu;
    seed ^= seed >> 16;
    const double phase = static_cast<double>(seed) / 4294967296.0;
    return (std::floor(now / period - phase + 1e-9) + 1 + phase) * period;
}
}

double zombiePerceptionPeriod(double squaredDistance) {
    return squaredDistance <= 100.0 ? 0.1 : squaredDistance <= 900.0 ? 0.2 : 1.0;
}

bool ZombiePerceptionClock::due(double now, double squaredDistance, std::size_t zombie) {
    return dueEvery(now, zombiePerceptionPeriod(squaredDistance), zombie);
}

bool ZombiePerceptionClock::dueEvery(double now, double nextPeriod, std::size_t zombie) {
    if (!initialized) {
        initialized = true;
        period = nextPeriod;
        nextSeconds = nextSlot(now, period, zombie);
        return true; // Activation receives one immediate observation.
    }
    if (nextPeriod != period) {
        // Entering a faster band cannot retain a distant one-second deadline.
        // A slower band takes effect after at most one already scheduled check.
        if (nextPeriod < period) nextSeconds = std::min(nextSeconds, nextSlot(now, nextPeriod, zombie));
        period = nextPeriod;
    }
    if (now + 1e-9 < nextSeconds) return false;
    nextSeconds = nextSlot(now, period, zombie);
    return true; // At most one observation; never replay missed checks after a stall.
}

namespace {
constexpr float closeRange2 = 12 * 12;
constexpr float detailRange2 = 30 * 30;
constexpr float detectionRange2 = 50 * 50;

bool inSwipeArc(glm::vec3 forward, glm::vec3 toPlayer) {
    const glm::vec2 facing(forward.x, forward.z);
    const float ahead = glm::dot(facing, glm::vec2(toPlayer.x, toPlayer.z));
    // Include both 90-degree edges despite roundoff in the root rotation.
    return glm::dot(facing, facing) > 1e-8f && std::isfinite(ahead) && ahead >= -1e-6f;
}

ZombieObservation sample(const ZombieInstance& instance, const ZombiePlayer& player,
                         const CollisionWorld& world, float squaredDistance, std::size_t& rayCount,
                         bool scheduled, bool anyClearEnough, ZombieSightCone cone) {
    auto* trace = ZombieTrace::active;
    if (trace) trace->probe = {"fov"};
    const auto feet = glm::vec3(instance.restRoot[3]);
    const bool rig = scheduled && player.rigSight;
    std::array<glm::vec3, 4> fallback;
    if (!rig) fallback = player.sightPoints();
    const auto* points = rig ? player.rigSight->points.data() : fallback.data();
    const auto forward = glm::vec3(instance.restRoot[2]);
    if (cone == ZombieSightCone::swipeContact) {
        // A committed hand can catch a player sliding past either shoulder.
        // Use the body center, even when the head leans back into view.
        if (!inSwipeArc(forward, player.feet - feet)) return {};
    } else if (!zombiePlayerInFov(feet, forward, player.feet) &&
               (player.leanOffset == glm::vec3(0) || !zombiePlayerInFov(feet, forward, points[0]))) return {};
    const auto eyes = feet + glm::vec3(0, 1.65f, 0);
    if (trace) trace->probe.reason = "water";
    if (world.water().obscures(eyes, points[0])) return {};
    if (trace) trace->probe.reason = "rays";
    const auto count = rig ? (squaredDistance <= detailRange2 ? 7u : 3u) : player.sightPointCount();
    unsigned clear = 0;
    for (std::size_t i = 0; i < count; ++i) {
        ++rayCount;
        const auto barrier = world.perceptionBarrier(eyes, points[i]);
        if (trace) trace->probe.rays[trace->probe.count++] = barrier;
        if (barrier == SightBarrier::clear) ++clear;
        // A clear head, chest and pelvis are enough. Even a completely
        // blocked centre can leave a shoulder or knee visible at a corner.
        if (rig && clear == 3 && i == 2) return {ZombieSight::full, clear};
        if (!scheduled && clear && (anyClearEnough || clear < i + 1)) return {ZombieSight::partial, clear};
    }
    return {clear == count ? ZombieSight::full : clear ? ZombieSight::partial : ZombieSight::none, clear};
}
} // namespace

ZombieSight sampleZombieSight(const ZombieInstance& instance, const ZombiePlayer& player,
                              const CollisionWorld& world, std::size_t& rayCount, bool anyClearEnough,
                              ZombieSightCone cone) {
    return sample(instance, player, world, 0, rayCount, false, anyClearEnough, cone).sight;
}

ZombieObservation observeZombiePlayer(const ZombieInstance& instance, const ZombiePlayer& player,
                                       const CollisionWorld& world, float squaredDistance,
                                       bool pursuing, std::size_t& rayCount) {
    if (!pursuing && squaredDistance > detectionRange2) {
        if (auto* trace = ZombieTrace::active) trace->probe = {"range"};
        return {};
    }
    return sample(instance, player, world, squaredDistance, rayCount, true, false, ZombieSightCone::normal);
}

bool ZombieObservation::reliable(float squaredDistance) const {
    return clear >= 2 || (clear == 1 && squaredDistance <= closeRange2);
}

void ZombieAwareness::observe(ZombieObservation view, float squaredDistance, double now, bool pursuing) {
    // Don't award a whole distant observation period for a first glimpse,
    // a missed slot, or a switch to an entirely different player.
    const double elapsed = lastCheck < 0 ? 0 : std::max(0., now - lastCheck);
    const auto prior = previous;
    previous = view.sight;
    lastCheck = now;
    // A weak glimpse cannot sustain a fix. Let prior evidence fade at the
    // normal rate instead of erasing it faster than complete concealment.
    const bool reliable = view.reliable(squaredDistance);
    if (view.sight == ZombieSight::none || (!reliable && (pursuing || investigating()))) {
        level = std::max(0., level - 20 * elapsed);
        return;
    }
    const bool close = squaredDistance <= closeRange2;
    const bool full = view.sight == ZombieSight::full;
    if (pursuing || (close && full)) {
        level = 100;
        return;
    }
    // Preserve the immediate close-range response to a partially exposed player.
    if (close) level = std::max(level, 50.);
    const double rate = full ? 100 : view.clear >= 2 ? 35 : 8;
    const double scale = squaredDistance <= detailRange2 ? 1 : squaredDistance <= 40 * 40 ? .6 : .3;
    const double duration = prior == ZombieSight::none ? 0 :
        std::min(elapsed, zombiePerceptionPeriod(squaredDistance) + 1./60);
    level = std::min(100., level + rate * scale * duration);
    // A single exposed point can draw a look, never supply a distant target.
    // Far recognition additionally needs two consecutive complete views.
    if (!reliable) level = std::min(level, 49.);
    else if (!full && view.clear == 1) level = std::min(level, 99.);
    else if (squaredDistance > detailRange2 && (!full || prior != ZombieSight::full || elapsed > 1.05))
        level = std::min(level, 99.);
}
} // namespace viewer
