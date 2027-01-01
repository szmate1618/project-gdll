#include "zombie_fence_search.hpp"
#include "zombie_behavior.hpp"
#include "zombie_crowd.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
constexpr float probeRange = 6.f; // Include followers a few rows back.
constexpr float clearance = ZombieCrowd::bodyRadius + .08f;

glm::vec2 xz(glm::vec3 v) { return {v.x, v.z}; }
glm::vec3 horizontal(glm::vec2 v) { return {v.x, 0, v.y}; }
glm::vec2 perpendicular(glm::vec2 v) { return {-v.y, v.x}; }

// Probe the first static surface at waist height. A wall, tree or body
// alone must never start a fence search. Use the same mapped panel test
// as player traversal, including sloping spans and either winding.
std::optional<Contact> panel(const CollisionWorld& world, glm::vec3 feet, glm::vec2 offset) {
    const auto start = feet + glm::vec3(0, .75f, 0);
    auto hit = world.staticSurface(start, start + horizontal(offset));
    if (!hit || std::abs(hit->normal.y) > .15f ||
        !world.fenceLip(hit->point, horizontal(perpendicular(xz(hit->normal))))) return {};
    return hit;
}

void align(ZombieFenceSearch& search, const Contact& hit) {
    search.face = xz(hit.point);
    search.inward = -glm::normalize(xz(hit.normal));
}

int chooseSide(ZombieCrowd& crowd, std::size_t id, glm::vec2 inward, glm::vec2 toward) {
    // Sample existing, bounded neighbour steering once. Keep the chosen
    // direction even when following the panel takes us farther from the goal.
    const auto along = perpendicular(inward);
    const float space = glm::dot(crowd.chaseDirection(id, inward * 2.f), along);
    if (std::abs(space) > .12f) return space > 0 ? 1 : -1;
    const float bias = glm::dot(toward, along);
    if (std::abs(bias) > .25f) return bias > 0 ? 1 : -1;
    return id % 2 ? 1 : -1;
}

void followPanel(ZombieFenceSearch& search, glm::vec3 feet, const CollisionWorld& world) {
    const auto here = xz(feet);
    auto along = perpendicular(search.inward) * float(search.side);
    // Inside corner: pick up the next panel before running into it.
    if (auto ahead = panel(world, feet, along * .85f)) {
        align(search, *ahead);
    } else if (auto beside = panel(world, feet, search.inward * probeRange)) {
        align(search, *beside);
    } else {
        // Clear the post by a body radius before turning. Commit across
        // the old fence line so an oblique goal cannot pull us back into it.
        const auto trailing = feet - horizontal(along * clearance);
        const float distance = glm::dot(search.face - here, search.inward);
        if (!panel(world, trailing, search.inward * probeRange)) {
            search.waypoint = here + search.inward * (distance + clearance * 2);
            search.crossing = true;
            return;
        }
    }
    along = perpendicular(search.inward) * float(search.side);
    const float distance = glm::dot(search.face - here, search.inward);
    // Give the front row some clearance. Leave room for parallel tracks
    // behind it instead of immediately compressing the crowd again.
    const float approach = std::clamp(distance - .6f, -.3f, .22f);
    search.waypoint = here + along + search.inward * approach;
}
} // namespace

FenceSteering zombieFenceDestination(ZombieBehavior& behavior, glm::vec3 feet, glm::vec3 destination,
                                     const CollisionWorld& world, ZombieCrowd& crowd, float seconds) {
    auto& search = behavior.fence;
    const auto here = xz(feet);
    const auto offset = xz(destination) - here;
    if (behavior.sight != ZombieSight::none) search.unseen = 0;
    // Stable variation also staggers geometry queries for a simultaneous jam.
    const float variation = float((behavior.zombie * 73u) % 101u) * .01f;
    const auto travel = here - search.progressFrom;
    if (search.stalled == 0 || glm::dot(travel, travel) > .55f * .55f) {
        search.progressFrom = here;
        search.stalled = 0;
    }
    search.stalled += seconds;
    if (!search.active()) {
        if (search.stalled < 2.f + variation) return {};
        search.stalled = 0;
        const float distance = glm::length(offset);
        if (distance < .01f || crowd.usingDoorway(behavior.zombie)) return {};
        const auto toward = offset / distance;
        const auto obstruction = panel(world, feet, toward * std::min(distance, probeRange));
        if (!obstruction) return {};
        align(search, *obstruction);
        search.side = chooseSide(crowd, behavior.zombie, search.inward, toward);
    }

    // A bend can put an unchanged goal on our side of just this panel.
    // Only a new sighting or physical passage warrants resuming pursuit.
    const bool crossed = search.crossing && glm::dot(here - search.face, search.inward) >= clearance;
    const bool sameSide = behavior.sight != ZombieSight::none &&
                          glm::dot(xz(destination) - search.face, search.inward) < 0;
    if (crossed || sameSide) {
        // A false opening or a second panel must not buy another full
        // search. Charge only time spent detouring, never free travel.
        const float spent = search.unseen;
        search = {};
        search.unseen = spent;
        return {};
    }

    if (behavior.sight == ZombieSight::none) search.unseen += seconds;
    const float patience = 22.f + 18.f * variation;
    const auto waypoint = [&](glm::vec2 point) {
        return FenceSteering{horizontal(point) + glm::vec3(0, feet.y, 0)};
    };
    const auto withdraw = [&] {
        return waypoint(here - search.inward + perpendicular(search.inward) * (.7f * float(search.side)));
    };
    if (search.unseen >= patience) return {std::nullopt, true};
    if (search.unseen >= patience - 4.f) return withdraw();

    if (search.stalled >= 1.5f + variation) {
        // A blocked gap or an opposing stream. Back out before trying the
        // other side. Retrying never renews interest in a stale target.
        search.side = -search.side;
        search.backOff = 1.f;
        search.stalled = search.refresh = 0;
        search.crossing = false;
    }
    if (search.backOff > 0) {
        search.backOff -= seconds;
        return withdraw();
    }
    search.refresh -= seconds;
    if (!search.crossing && search.refresh <= 0) {
        if (crowd.usingDoorway(behavior.zombie)) {
            search = {};
            return {};
        }
        // A visible player draws pursuers back along a long fence instead
        // of letting them run out of sight looking for a distant end.
        const auto along = perpendicular(search.inward) * float(search.side);
        if (behavior.sight != ZombieSight::none && glm::dot(offset, along) < -(6.f + 12.f * variation))
            search.side = -search.side;
        search.refresh = .1f;
        followPanel(search, feet, world);
    }
    return waypoint(search.waypoint);
}
} // namespace viewer
