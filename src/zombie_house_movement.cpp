#include "zombie_house_investigation.hpp"
#include "door_layer.hpp"
#include "floorplan_layer.hpp"
#include "zombie_layer.hpp"
#include "zombie_chase.hpp"
#include "zombie_movement.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
glm::vec2 xz(glm::vec3 p) { return {p.x, p.z}; }

bool firstTurnAfterSingleFileDoor(const HouseNavigationPath& path, std::size_t next, const DoorLayer& doors) {
    // The exit anchor sits between the door and the first turn. Static
    // floor clearance alone can cut that turn through the open panel.
    if (next < 2) return false;
    const auto door = path.points[next - 2].door;
    return door && doors.present(*door) && ZombieCrowd::isSingleFileDoor(doors.panel(*door).halfExtents.x);
}

bool clearSpot(const HouseNavigationGraph& graph, std::size_t room, glm::vec3 candidate,
               const CollisionWorld& world) {
    if (!graph.walkable(room, xz(candidate)) || graph.roomAt(candidate) != room) return false;
    const auto support = zombieStandingFeet(candidate, world);
    return support && std::abs(support->y - candidate.y) < .08f;
}
}

void ZombieHouseInvestigation::Route::replacePath(HouseNavigationPath replacement) {
    path = std::move(replacement);
    next = 0;
    planned = false;
    progress = {};
}

void ZombieHouseInvestigation::Route::planInvestigation(const HouseNavigationGraph& graph,
        const ZombieBehavior& behavior, glm::vec3 feet, const CollisionWorld& world) {
    planned = true;
    graph.shortenApproach(path, feet);
    if (!path.room) return;
    const auto room = *path.room;
    const auto center = graph.nodes()[graph.roomCenterNode(room)].point;
    // Keep the evidence intact. Speculative searches know only the next
    // room, while a sound can be high above its floor or inside a fixture.
    auto source = behavior.state == ZombieState::searching ? center : target;
    source.y = center.y;
    const auto assign = [&](glm::vec3 point) {
        return clearSpot(graph, room, point, world) && graph.finishInRoom(path, feet, point);
    };
    // Stable across updates and independent of the order of the crowd.
    // Leave some investigators on the source. Try closer spots in tight rooms.
    const auto id = behavior.zombie;
    if (id % 6 != 0) {
        const float angle = float((id * 137u) % 360u);
        const float radius = 1.1f + .4f * float((id / 2) % 5);
        for (int i = 0; i < 8; ++i) {
            const float a = glm::radians(angle + 90.f * i);
            const float r = i < 4 ? radius : .85f;
            if (assign(source + glm::vec3(std::cos(a), 0, std::sin(a)) * r)) return;
        }
    }
    if (!assign(source)) graph.finishInRoom(path, feet, center);
}

void ZombieHouseInvestigation::Route::recover(const HouseNavigationGraph& graph,
        const ZombieBehavior& behavior, glm::vec3 feet, glm::vec3 waypoint, const CollisionWorld& world) {
    if (progress.stalled >= 4.f) {
        // A jam can form a room away from the crossing. Penalize just the
        // next crossing on this retry. Never consult a hidden player's pose.
        const auto crossing = std::find_if(path.points.begin() + next, path.points.end(),
            [](const auto& p) { return p.door || p.stair; });
        const auto* busy = crossing == path.points.end() ? nullptr : &*crossing;
        const auto goal = behavior.state == ZombieState::searching ? path.points.back().point : target;
        auto travel = path.travel;
        if (travel == HouseNavigationPath::Travel::entering && graph.roomAt(feet))
            travel = HouseNavigationPath::Travel::inside;
        auto retry = pursuit ? graph.pursuit(feet, goal, behavior.targetVelocity, busy, travel)
                             : graph.route(feet, goal, busy, travel);
        if (!retry.points.empty()) replacePath(std::move(retry));
        else progress = {};
        return;
    }
    // Try one side, then the other. The ordinary movement sweep still
    // checks live props, other bodies, ground support and player collision.
    const auto room = graph.roomAt(feet);
    const auto delta = xz(waypoint - feet);
    const bool left = (behavior.zombie + progress.attempts) % 2 == 0;
    ++progress.attempts;
    if (!room || glm::length(delta) < .01f) return;
    const auto side = glm::normalize(glm::vec3(-delta.y, 0, delta.x)) * (left ? .85f : -.85f);
    const auto step = feet + side;
    if (graph.clearFloorSegment(feet, step) && graph.clearFloorSegment(step, waypoint) &&
        clearSpot(graph, *room, step, world)) progress.sidestep = step;
}

bool ZombieHouseInvestigation::waitForStair(const Route& route, std::size_t id, glm::vec3 feet, float seconds) {
    const auto& points = route.path.points;
    // Include the short landing anchor before the flight. A waiting body
    // must leave room for the previous one to turn off the centerline.
    float ahead = 0;
    for (std::size_t i = route.next; i < points.size() && ahead < 1.f; ++i) {
        if (!points[i].stair) {
            ahead += glm::distance(feet, points[i].point);
            feet = points[i].point;
            continue;
        }
        const float remaining = ahead + glm::distance(feet, points[i].point);
        const auto key = std::make_pair(route.generation, *points[i].stair);
        auto& flight = flights_.try_emplace(key, Flight{id, step_, remaining}).first->second;
        if (flight.owner != id) {
            if (flight.stalled < 2.f) return true;
            flight = {id, step_, remaining};
        }
        flight.step = step_;
        flight.stalled += seconds;
        if (remaining < flight.remaining - .03f) {
            flight.remaining = remaining;
            flight.stalled = 0;
        }
        break;
    }
    return false;
}

bool ZombieHouseInvestigation::move(ZombieBehavior& behavior, ZombieInstance& instance, float seconds,
                                    const CollisionWorld& world, ZombieCrowd& crowd,
                                    std::optional<glm::vec3>* doorContact, const AnimatedModel* asset) {
    if (doorContact) doorContact->reset();
    const auto found = routes_.find(behavior.zombie);
    if (found == routes_.end()) { stopZombieLocomotion(instance); return false; }
    auto& route = found->second;
    if (route.path.points.empty()) { stopZombieLocomotion(instance); return false; } // No valid graph path: never cut through walls.
    const auto* graph = floorplans_->navigationGraph(route.house);
    if (!graph || graph->generation() != route.generation) { stopZombieLocomotion(instance); return false; }
    if (!route.pursuit && !route.planned)
        route.planInvestigation(*graph, behavior, glm::vec3(instance.restRoot[3]), world);
    const auto arrived = [&] {
        if (route.next < route.path.points.size()) return false;
        if (route.path.travel != HouseNavigationPath::Travel::leaving) return true;
        // The street landing is a waypoint, not the sound or last sighting.
        // Resume ordinary movement (or route into a second house) next tick.
        routes_.erase(found);
        if (behavior.state == ZombieState::houseInvestigating) behavior.state = ZombieState::investigating;
        return false;
    };
    const auto reached = [&](glm::vec3 target) {
        const auto feet = glm::vec3(instance.restRoot[3]);
        return glm::length(glm::vec2(feet.x - target.x, feet.z - target.z)) < .07f && std::abs(feet.y - target.y) < .25f;
    };
    while (route.next < route.path.points.size()) {
        auto next = route.next;
        const bool door = route.path.points[next].door && next + 1 < route.path.points.size();
        if (door) ++next; // Cross to the next room's centerline anchor, not just the panel plane.
        const auto target = route.path.points[next].point;
        const auto start = glm::vec3(instance.restRoot[3]);
        const auto& points = route.path.points;
        auto& progress = route.progress;
        const float remaining = glm::distance(start, target);
        // A room corner may be rounded only if the next leg still has full
        // body clearance. Keep both sides of doors and flights aligned.
        const bool interior = !door && !points[next].stair &&
            (!next || (!points[next-1].door && !points[next-1].stair));
        const bool shortcut = interior && next + 1 < points.size() &&
            !points[next+1].door && !points[next+1].stair && remaining < .75f &&
            !firstTurnAfterSingleFileDoor(route.path, next, floorplans_->doors()) &&
            graph->clearFloorSegment(start, points[next+1].point);
        const auto advance = [&] {
            if (door) graph->clearDoorTurn(route.path, next, floorplans_->doors());
            route.next = next + 1;
            progress = {};
        };
        // A queue can push its leader past the 45 cm approach anchor.
        // Let local doorway guidance take over at an open panel instead
        // of requiring the leader to back up into the crowd.
        const bool atDoor = !door && next + 2 < points.size() && points[next + 1].door &&
            remaining < .6f && progress.stalled >= .45f && std::abs(start.y - target.y) < .25f &&
            std::abs(floorplans_->doors().angle(*points[next + 1].door)) >= glm::radians(80.f);
        if (reached(target) || shortcut || atDoor) { advance(); continue; }
        if (waitForStair(route, behavior.zombie, start, seconds)) {
            stopZombieLocomotion(instance);
            return false;
        }
        const auto queued = door ? crowd.doorwayDestination(behavior.zombie, target, world) : std::nullopt;
        if (progress.sidestep && reached(*progress.sidestep)) progress.sidestep.reset();
        const auto destination = queued.value_or(progress.sidestep.value_or(target));
        const glm::vec2 offset(destination.x - start.x, destination.z - start.z);
        const float distance = glm::length(offset);
        if (distance < 1e-5f) { stopZombieLocomotion(instance); return false; }
        // Slow the run on a flight so the leader can turn at the landing.
        const float speed = behavior.state != ZombieState::chasing ? 1.2f :
                            route.path.points[next].stair ? 2.f : 3.f;
        const auto velocity = offset / distance * std::min(speed*zombieWaterSpeed(start,world,offset/distance), distance / seconds);
        if (asset && doorContact && approachZombieDoor(instance, *asset, destination, glm::length(velocity) * seconds,
                                                       world, crowd, behavior.zombie, *doorContact)) return false;
        const auto movement = moveZombieBody(start, start + glm::vec3(velocity.x, 0, velocity.y) * seconds, world, &crowd, behavior.zombie,
                                            &behavior.groundCache, &behavior.contactCache);
        if (doorContact) *doorContact = movement.doorContact;
        applyZombieLocomotion(instance, velocity, movement, speed, seconds);
        if (reached(target)) {
            advance();
        } else if (!queued && !movement.doorContact && !movement.overDrop) {
            if (progress.bestDistance < 0 || remaining < progress.bestDistance - .05f) {
                progress = {};
                progress.bestDistance = remaining;
            } else progress.stalled += seconds;
            // A neighbour can occupy the assigned spot. Start scanning
            // nearby only in the correct room and with a clear final leg.
            if (!route.pursuit && next + 1 == points.size() && progress.stalled >= .75f &&
                remaining < .8f && graph->roomAt(start) == route.path.room && graph->clearFloorSegment(start, target)) {
                route.next = points.size();
            } else if (progress.stalled >= 4.f || (interior &&
                       ((progress.attempts == 0 && progress.stalled >= .75f) ||
                        (progress.attempts == 1 && progress.stalled >= 2.f)))) {
                route.recover(*graph, behavior, start, target, world);
            }
        }
        return arrived();
    }
    stopZombieLocomotion(instance); return arrived();
}
} // namespace viewer
