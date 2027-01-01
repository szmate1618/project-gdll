#include "zombie_house_investigation.hpp"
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
std::optional<glm::vec3> ZombieHouseInvestigation::streetApproach(std::size_t id) const {
    const auto found = routes_.find(id);
    if (found == routes_.end() || found->second.next != 0) return {};
    const auto& path = found->second.path;
    if (path.travel != HouseNavigationPath::Travel::entering || path.points.empty() || path.points.front().door) return {};
    return path.points.front().point;
}

bool ZombieHouseInvestigation::prepare(ZombieBehavior& behavior, glm::vec3 feet) {
    using Travel = HouseNavigationPath::Travel;
    const bool chasing = behavior.state == ZombieState::chasing;
    if (!chasing && behavior.state != ZombieState::investigating && behavior.state != ZombieState::houseInvestigating) {
        erase(behavior.zombie);
        return false;
    }
    const auto select = [&](bool guided) {
        if (!chasing) behavior.state = guided ? ZombieState::houseInvestigating : ZombieState::investigating;
        return guided;
    };
    if (!floorplans_ || !floorplans_->residentCount()) {
        erase(behavior.zombie);
        return select(false);
    }
    // A partial sighting or interrupted chase can leave a moving target
    // in the investigation state. Noise always clears observed velocity.
    const bool pursuit = chasing || glm::dot(behavior.targetVelocity, behavior.targetVelocity) > .01f;
    const auto useRoute = [pursuit](const HouseNavigationPath& path) {
        // Keep a same-house investigator waiting for an unreachable room.
        // An unsupported street crossing leaves ordinary steering in charge.
        return !path.points.empty() || (!pursuit && path.travel == Travel::inside);
    };
    const auto found = routes_.find(behavior.zombie);
    if (found != routes_.end()) {
        auto& route = found->second;
        const auto* graph = floorplans_->navigationGraph(route.house);
        // Reuse the approach between nearby observations. On sight loss
        // finish the exact last crossing, even if it was less than 50 cm away.
        const bool approaching = pursuit && behavior.sight != ZombieSight::none &&
            route.next + 1 < route.path.points.size() && glm::distance(behavior.target, route.target) < .5f;
        if (route.pursuit == pursuit && graph && graph->generation() == route.generation &&
            (behavior.target == route.target || approaching)) {
            const bool guided = useRoute(route.path);
            if (!route.path.checkFixtures || behavior.sight == ZombieSight::none ||
                route.approachCheckedSeconds == behavior.targetObservedSeconds) return select(guided);
            // Rounding a fixture can open the direct approach even when the
            // player hasn't moved. Replan only when that answer changes.
            route.approachCheckedSeconds = behavior.targetObservedSeconds;
            if (graph->fixtureBlocksApproach(feet, behavior.target) == guided) return select(guided);
        }
    }

    // Only the evidence and the actor's own feet determine a crossing. For
    // two different buildings, leave the first before planning the second.
    const auto origin = floorplans_->navigationHouse(feet);
    const auto destination = floorplans_->navigationHouse(behavior.target);
    const auto& house = origin ? origin : destination;
    const auto travel = !origin ? Travel::entering : origin != destination ? Travel::leaving : Travel::inside;
    const bool continuing = found != routes_.end() && house && found->second.house == *house;
    if (!house || (travel == Travel::inside && !pursuit && !continuing &&
                   !std::binary_search(playerHouses_.begin(), playerHouses_.end(), *house))) {
        erase(behavior.zombie);
        return select(false);
    }
    const auto& graph = *floorplans_->navigationGraph(*house);
    if (continuing && !pursuit && !found->second.pursuit && graph.generation() == found->second.generation &&
        travel != Travel::leaving && !found->second.path.points.empty() && found->second.path.room &&
        graph.roomAt(behavior.target) == found->second.path.room) {
        found->second.target = behavior.target;
        return select(true);
    }
    auto path = pursuit ? graph.pursuit(feet, behavior.target, behavior.targetVelocity, nullptr, travel)
                        : graph.route(feet, behavior.target, nullptr, travel);
    const bool guided = useRoute(path);
    routes_.insert_or_assign(behavior.zombie, Route{*house, graph.generation(), behavior.target, std::move(path),
                                                   0, pursuit, behavior.targetObservedSeconds});
    return select(guided);
}
} // namespace viewer
