#include "zombie_house_investigation.hpp"

#include "floorplan_layer.hpp"
#include "zombie_chase.hpp"
#include "zombie_layer.hpp"

#include <algorithm>
#include <utility>

namespace viewer {
namespace {
struct Persistence {
    double scanSeconds, totalSeconds;
    unsigned rooms;
};

Persistence persistence(std::size_t id) {
    // Stable across pool removals, streaming and replays. Only the active
    // search needs a deadline and a count of remaining rooms.
    const auto bucket = (static_cast<std::uint32_t>(id) * 2654435769u) % 100u;
    if (bucket < 25) return {2.5, 2.5, 0};
    if (bucket < 75) return {5, 5, 0};
    if (bucket < 95) return {5, 18, 1};
    return {6, 30, 2};
}

glm::vec2 facing(const ZombieInstance& instance) {
    return {instance.restRoot[2].x, instance.restRoot[2].z};
}

// Inspect only portals of the current room. Prioritize a door along the
// last observed motion, falling back to the heading on arrival.
std::optional<glm::vec3> nextRoom(const HouseNavigationGraph& graph, std::size_t center,
                                  std::optional<std::size_t> previous, glm::vec3 feet, glm::vec2 heading) {
    using Kind = HouseNavigationGraph::Kind;
    std::optional<glm::vec3> result;
    float best = -2.f;
    for (const auto& exit : graph.edges()[center]) {
        const auto& door = graph.nodes()[exit.to];
        if (door.kind != Kind::Door) continue;
        const glm::vec2 offset(door.point.x - feet.x, door.point.z - feet.z);
        const auto score = glm::dot(heading, offset) / std::max(.01f, glm::length(offset));
        if (score <= best) continue;
        for (const auto& entry : graph.edges()[exit.to]) {
            const auto& neighbor = graph.nodes()[entry.to];
            if (neighbor.kind != Kind::RoomCenter || entry.to == center || entry.to == previous) continue;
            best = score;
            result = neighbor.point;
            break;
        }
    }
    return result;
}
} // namespace

bool ZombieHouseInvestigation::beginSearch(ZombieBehavior& behavior, const ZombieInstance& instance, double now) {
    if (behavior.sight != ZombieSight::none || behavior.perceptionSuspended) return false;
    const auto found = routes_.find(behavior.zombie);
    if (found == routes_.end()) return false;
    auto& route = found->second;
    const auto* graph = floorplans_->navigationGraph(route.house);
    if (!graph || graph->generation() != route.generation) return false;
    const auto room = graph->roomAt(glm::vec3(instance.restRoot[3]));
    if (!room) return false;

    const auto policy = persistence(behavior.zombie);
    route.search = {now + policy.totalSeconds, now, facing(instance), std::nullopt, policy.rooms};
    route.replacePath({room, {}});
    route.pursuit = false;
    behavior.state = ZombieState::searching;
    return true;
}

bool ZombieHouseInvestigation::stepSearch(ZombieBehavior& behavior, ZombieInstance& instance, float seconds,
                                          double now, const CollisionWorld& world, ZombieCrowd& crowd,
                                          std::optional<glm::vec3>& doorContact, const AnimatedModel* asset) {
    const auto found = routes_.find(behavior.zombie);
    if (found == routes_.end() || behavior.perceptionSuspended) return true;
    auto& route = found->second;
    auto& search = route.search;
    const auto* graph = floorplans_->navigationGraph(route.house);
    if (!graph || graph->generation() != route.generation || now >= search.deadline) return true;

    if (route.next < route.path.points.size()) {
        if (move(behavior, instance, seconds, world, crowd, &doorContact, asset)) {
            stopZombieLocomotion(instance);
            search.forward = facing(instance);
            search.scanStart = now;
        }
        return false;
    }

    const double elapsed = now - search.scanStart;
    const auto duration = persistence(behavior.zombie).scanSeconds;
    if (elapsed < duration) {
        // Sweep across both sides of the original heading, then look ahead.
        // Normal staggered sight checks continue throughout the turn.
        const auto right = glm::vec2(search.forward.y, -search.forward.x);
        const float side = elapsed < duration * .25 ? -1.f : elapsed < duration * .75 ? 1.f : 0.f;
        turnZombieToward(instance, search.forward + right * (1.7f * side), seconds);
        return false;
    }
    if (!search.roomsLeft) return true;
    const auto feet = glm::vec3(instance.restRoot[3]);
    const auto center = graph->roomCenterNode(*route.path.room);
    const auto velocity = behavior.targetVelocity;
    const auto heading = glm::dot(velocity, velocity) > .01f ? glm::normalize(velocity) : search.forward;
    const auto goal = nextRoom(*graph, center, search.previousCenter, feet, heading);
    if (!goal) return true;
    route.replacePath(graph->route(feet, *goal));
    search.previousCenter = center;
    --search.roomsLeft;
    return route.path.points.empty();
}

bool ZombieHouseInvestigation::followNoise(ZombieBehavior& behavior, glm::vec3 feet, glm::vec3 sound, double now) {
    const auto found = routes_.find(behavior.zombie);
    if (found == routes_.end()) return false;
    auto& route = found->second;
    const auto* graph = floorplans_->navigationGraph(route.house);
    if (!graph || graph->generation() != route.generation ||
        floorplans_->navigationHouse(sound) != route.house) return false;
    const auto room = graph->roomAt(sound);
    if (!room) return false;
    // Keep progress between footsteps in one room, even on a speculative
    // walk that has just been confirmed by sound.
    if (route.pursuit || room != route.path.room) {
        using Travel = HouseNavigationPath::Travel;
        const auto travel = floorplans_->navigationHouse(feet) == route.house ? Travel::inside : Travel::entering;
        auto path = graph->route(feet, sound, nullptr, travel);
        if (path.points.empty()) return false;
        route.replacePath(std::move(path));
        behavior.investigation = {};
        route.pursuit = false;
    }
    if (behavior.state == ZombieState::searching && route.next == route.path.points.size()) {
        // Already scanning this room. Turn the sweep toward the sound
        // without restarting the timer or walking back to the center.
        const glm::vec2 offset(sound.x - feet.x, sound.z - feet.z);
        if (glm::dot(offset, offset) > .01f) route.search.forward = glm::normalize(offset);
    } else behavior.state = ZombieState::houseInvestigating;
    behavior.target = route.target = sound;
    behavior.targetVelocity = glm::vec2(0);
    behavior.targetObservedSeconds = now;
    return true;
}
} // namespace viewer
