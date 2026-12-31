#include "zombie_house_investigation.hpp"
#include "building_footprints.hpp"
#include "floorplan_layer.hpp"
#include "zombie_layer.hpp"
#include "zombie_chase.hpp"
#include "zombie_movement.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
void ZombieHouseInvestigation::setFloorplans(const FloorplanLayer* floorplans) {
    if (floorplans != floorplans_) { clear(); playerHouses_.clear(); }
    floorplans_ = floorplans;
}
void ZombieHouseInvestigation::updatePlayers(const ZombiePlayer& player, const std::vector<ZombiePlayer>* players) {
    ++step_;
    for (auto it = flights_.begin(); it != flights_.end();) {
        if (it->second.step + 1 < step_) it = flights_.erase(it);
        else ++it;
    }
    playerHouses_.clear();
    if (players) { for (const auto& candidate : *players) if (candidate.house) playerHouses_.emplace_back(*candidate.house); }
    else if (player.house) playerHouses_.emplace_back(*player.house);
    std::sort(playerHouses_.begin(), playerHouses_.end());
    playerHouses_.erase(std::unique(playerHouses_.begin(), playerHouses_.end()), playerHouses_.end());
}
bool ZombieHouseInvestigation::preparePursuit(const ZombieBehavior& behavior, glm::vec3 feet) {
    if (!floorplans_ || !floorplans_->residentCount()) { erase(behavior.zombie); return false; }
    const auto found = routes_.find(behavior.zombie);
    if (found != routes_.end()) {
        const auto& route = found->second;
        const auto* graph = floorplans_->navigationGraph(route.house);
        // Reuse the approach between nearby observations. On sight loss
        // finish the exact last crossing, even if it was less than 50 cm away.
        const bool approaching = behavior.sight != ZombieSight::none &&
            route.next + 1 < route.path.points.size() && glm::distance(behavior.target, route.target) < .5f;
        if (route.pursuit && graph && graph->generation() == route.generation &&
            (behavior.target == route.target || approaching))
            return !route.path.points.empty();
        routes_.erase(found);
    }
    const auto& footprints = floorplans_->footprints();
    const auto house = footprints.find(feet);
    if (!house || !footprints.contains(*house, behavior.target)) return false;
    const auto* graph = floorplans_->navigationGraph(*house);
    if (!graph) return false;
    auto path = graph->pursuit(feet, behavior.target, behavior.targetVelocity);
    const bool guided = !path.points.empty();
    routes_.emplace(behavior.zombie, Route{*house, graph->generation(), behavior.target, std::move(path), 0, true});
    return guided;
}

bool ZombieHouseInvestigation::prepare(ZombieBehavior& behavior, glm::vec3 feet) {
    if (behavior.state == ZombieState::chasing) return preparePursuit(behavior, feet);
    if (behavior.state != ZombieState::investigating && behavior.state != ZombieState::houseInvestigating) {
        erase(behavior.zombie); return false;
    }
    // A partial sighting or an interrupted chase can leave a moving target
    // in the investigation state. Noise always clears observed velocity.
    if (glm::dot(behavior.targetVelocity, behavior.targetVelocity) > .01f) {
        const bool guided = preparePursuit(behavior, feet);
        behavior.state = guided ? ZombieState::houseInvestigating : ZombieState::investigating;
        return guided;
    }
    auto found = routes_.find(behavior.zombie);
    if (found != routes_.end() && found->second.pursuit) { routes_.erase(found); found = routes_.end(); }
    if (found == routes_.end() && behavior.state == ZombieState::houseInvestigating) behavior.state = ZombieState::investigating;
    if (found != routes_.end()) {
        const auto* graph = floorplans_ ? floorplans_->navigationGraph(found->second.house) : nullptr;
        if (graph && graph->generation() == found->second.generation && behavior.target == found->second.target) {
            behavior.state = ZombieState::houseInvestigating; return true;
        }
        if (graph && floorplans_->footprints().contains(found->second.house, behavior.target)) {
            if (graph->generation() != found->second.generation || graph->roomAt(behavior.target) != found->second.path.room) {
                found->second.generation = graph->generation();
                found->second.path = graph->route(feet, behavior.target); found->second.next = 0;
            }
            found->second.target = behavior.target;
            behavior.state = ZombieState::houseInvestigating; return true;
        }
        routes_.erase(found); behavior.state = ZombieState::investigating;
    }
    if (!floorplans_) return false;
    for (const auto& house : playerHouses_) {
        if (!floorplans_->footprints().contains(house, feet) || !floorplans_->footprints().contains(house, behavior.target)) continue;
        const auto* graph = floorplans_->navigationGraph(house);
        if (!graph) continue;
        routes_.emplace(behavior.zombie, Route{house, graph->generation(), behavior.target, graph->route(feet, behavior.target), 0});
        behavior.state = ZombieState::houseInvestigating; return true;
    }
    return false;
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
    const auto reached = [&](glm::vec3 target) {
        const auto feet = glm::vec3(instance.restRoot[3]);
        return glm::length(glm::vec2(feet.x - target.x, feet.z - target.z)) < .07f && std::abs(feet.y - target.y) < .25f;
    };
    while (route.next < route.path.points.size()) {
        auto next = route.next;
        const bool door = route.path.points[next].door && next + 1 < route.path.points.size();
        if (door) ++next; // Cross to the next room's centerline anchor, not just the panel plane.
        const auto target = route.path.points[next].point;
        if (reached(target)) { route.next = next + 1; continue; }
        const auto start = glm::vec3(instance.restRoot[3]);
        if (waitForStair(route, behavior.zombie, start, seconds)) {
            stopZombieLocomotion(instance);
            return false;
        }
        const auto queued = door ? crowd.doorwayDestination(behavior.zombie, target, world) : std::nullopt;
        const auto destination = queued.value_or(target);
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
        if (reached(target)) route.next = next + 1;
        return route.next == route.path.points.size();
    }
    stopZombieLocomotion(instance); return true;
}
} // namespace viewer
