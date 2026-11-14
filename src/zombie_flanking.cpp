#include "zombie_flanking.hpp"
#include "zombie_behavior.hpp"
#include "zombie_layer.hpp"
#include "zombie_movement.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
std::uint64_t choice(std::size_t id, std::uint32_t attempt) {
    auto value = std::uint64_t(id) + std::uint64_t(attempt) * 0x9e3779b97f4a7c15ull;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
    return value ^ (value >> 31);
}
}

std::optional<glm::vec3> zombieFlankDestination(ZombieBehavior& behavior, const ZombieInstance& instance,
                                              const CollisionWorld& world, float seconds, double now) {
    auto& flank = behavior.flanking;
    const auto feet = glm::vec3(instance.restRoot[3]);
    const auto offset = feet - behavior.target;
    const float distance = glm::length(glm::vec2(offset.x, offset.z));
    if (behavior.state != ZombieState::chasing || behavior.lunge.phase != ZombieLunge::Phase::ready ||
        distance < 1.3f || distance > 7.f || std::abs(offset.y) > .75f) {
        flank.cancel();
        return std::nullopt;
    }
    const auto outward = glm::vec2(offset.x, offset.z) / distance;
    if (flank.side) {
        // Finish after circling 100 degrees, or abandon a stale/blocked plan.
        // A lost sighting can finish this short arc around the remembered
        // position; it never supplies the unseen player's live position.
        if (now >= flank.untilSeconds || glm::distance(behavior.target, flank.initialTarget) > 3.f ||
            glm::dot(outward, flank.initialBearing) <= -.17364818f ||
            !zombieHasPassingClearance(feet, world)) {
            flank.cancel();
            return std::nullopt;
        }
    } else {
        if (behavior.sight == ZombieSight::none || now < flank.nextDecisionSeconds) {
            flank.stalledSeconds = 0;
            return std::nullopt;
        }
        const auto velocity = glm::vec2(instance.locomotionVelocity.x, instance.locomotionVelocity.z);
        flank.stalledSeconds = glm::dot(velocity, -outward) < .8f ? flank.stalledSeconds + seconds : 0;
        if (flank.stalledSeconds < .45f) return std::nullopt;
        const auto selected = choice(behavior.zombie, flank.attempts++);
        flank.stalledSeconds = 0;
        flank.nextDecisionSeconds = now + 4.0 + double(selected % 100) * .01;
        // Most continue pressing forward; decisions and sides are stable
        // across replays, rather than changing randomly every movement step.
        if (selected % 3 != 0 || !zombieHasPassingClearance(feet, world)) return std::nullopt;
        flank.side = selected & 1 ? 1 : -1;
        flank.initialBearing = outward;
        flank.initialTarget = behavior.target;
        flank.untilSeconds = now + 2.5;
    }

    // A rolling waypoint 35 degrees ahead follows an outer arc rather than
    // cutting straight through the bodies already attacking the player.
    constexpr float cosine = .81915204f, sine = .57357644f;
    const auto bearing = outward * cosine + glm::vec2(-outward.y, outward.x) * (sine * float(flank.side));
    const float radius = std::clamp(distance, 2.f, 3.f);
    return behavior.target + glm::vec3(bearing.x * radius, 0, bearing.y * radius);
}
} // namespace viewer
