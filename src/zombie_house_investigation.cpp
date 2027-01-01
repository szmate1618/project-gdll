#include "zombie_house_investigation.hpp"
#include "building_footprints.hpp"
#include "floorplan_layer.hpp"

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
        auto& route = found->second;
        const auto* graph = floorplans_->navigationGraph(route.house);
        // Reuse the approach between nearby observations. On sight loss
        // finish the exact last crossing, even if it was less than 50 cm away.
        const bool approaching = behavior.sight != ZombieSight::none &&
            route.next + 1 < route.path.points.size() && glm::distance(behavior.target, route.target) < .5f;
        if (route.pursuit && graph && graph->generation() == route.generation &&
            (behavior.target == route.target || approaching)) {
            const bool guided = !route.path.points.empty();
            if (!route.path.checkFixtures || behavior.sight == ZombieSight::none ||
                route.approachCheckedSeconds == behavior.targetObservedSeconds) return guided;
            // Rounding a fixture can open the direct approach even when the
            // player hasn't moved. Replan only when that answer changes.
            route.approachCheckedSeconds = behavior.targetObservedSeconds;
            if (graph->fixtureBlocksApproach(feet, behavior.target) == guided) return guided;
        }
        routes_.erase(found);
    }
    const auto& footprints = floorplans_->footprints();
    const auto house = footprints.find(feet);
    if (!house || !footprints.contains(*house, behavior.target)) return false;
    const auto* graph = floorplans_->navigationGraph(*house);
    if (!graph) return false;
    auto path = graph->pursuit(feet, behavior.target, behavior.targetVelocity);
    const bool guided = !path.points.empty();
    routes_.emplace(behavior.zombie, Route{*house, graph->generation(), behavior.target, std::move(path),
                                          0, true, behavior.targetObservedSeconds});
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
                found->second.replacePath(graph->route(feet, behavior.target));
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
} // namespace viewer
