#include "zombie_update_profile.hpp"
#include "zombie_layer.hpp"
#include "zombie_chase.hpp"
#include "zombie_movement.hpp"
#include "zombie_navigation.hpp"
#include "simulation_clock.hpp"
#include "sleep_plan.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>
#include <cmath>

namespace viewer {
namespace {
constexpr float walkSpeed = 1.2f;

bool followScenarioRoute(ZombieInstance& instance, glm::vec3 destination, float seconds,
                         const CollisionWorld& world, ZombieCrowd& crowd, std::size_t id,
                         ZombieNavigation& navigation, WalkingGroundCache& groundCache,ContactCandidates& contacts,TravelerPlan& travel,
                         bool distant) {
    const auto start = glm::vec3(instance.restRoot[3]);
    if (glm::length(glm::vec2(destination.x-start.x,destination.z-start.z)) <= 1e-4f) {
        return true;
    }
    // Spend a shorter travel budget on submerged segments, including cached
    // distant routes. Record actual velocity against the full elapsed time.
    const auto step=moveScenarioTraveler(id,start,seconds*zombieWaterSpeed(start,world),world,navigation,crowd,groundCache,contacts,travel,distant);
    const auto& movement=step.movement;
    navigation.recordMovement(id,start,movement.feet,seconds);
    applyZombieLocomotion(instance,step.velocity,movement,walkSpeed,seconds);
    if (instance.falling) {
        travel = {};
        return false;
    }
    return glm::length(glm::vec2(destination.x - movement.feet.x, destination.z - movement.feet.z)) <= 1e-4f;
}
} // namespace

void ZombieLayer::clearScenarioRoutes() {
    for (const auto& entry : scenarioRoutes_) navigation_->reset(entry.first);
    scenarioRoutes_.clear();
    scenarioStops_.clear();
    scenarioPopulation_ = 0;
}

void ZombieLayer::setScenarioRoutes(const std::vector<std::optional<glm::vec3>>& destinations,
                                    const std::vector<ZombieRouteContinuation>& continuations, std::size_t first, bool append) {
    const auto travelers = std::count_if(destinations.begin(), destinations.end(),
        [](const auto& goal) { return goal.has_value(); });
    if (first > instances.size() || destinations.size() > instances.size() - first || (travelers && !navigation_))
        throw std::invalid_argument("Scenario routes need reserved slots and navigation for travel");
    std::size_t stopCount = 2 * travelers;
    for (std::size_t i = 0; i < continuations.size(); ++i) {
        const auto& extra = continuations[i];
        if (extra.id >= destinations.size() || !destinations[extra.id] || (i && extra.id <= continuations[i-1].id))
            throw std::invalid_argument("Scenario continuations require distinct traveler IDs in increasing order");
        stopCount += extra.remaining.size() + (extra.mode == ZombieRouteMode::circular);
    }

    if (!append) clearScenarioRoutes();
    scenarioRoutes_.reserve(scenarioRoutes_.size()+travelers);
    scenarioStops_.reserve(scenarioStops_.size()+stopCount);
    auto next = continuations.begin();
    for (std::size_t i = 0; i < destinations.size(); ++i) {
        if (!destinations[i]) continue;
        const auto id = first + i;
        auto& route = scenarioRoutes_.emplace_back(id, ScenarioRoute{}).second;
        route.first = scenarioStops_.size();
        const auto spawn = glm::vec3(instances[id].restRoot[3]);
        scenarioStops_.push_back({spawn});
        scenarioStops_.push_back({*destinations[i]});
        if (next != continuations.end() && next->id == i) {
            route.mode = next->mode;
            for (const auto feet : next->remaining) scenarioStops_.push_back({feet});
            if (route.mode == ZombieRouteMode::circular) scenarioStops_.push_back({spawn});
            ++next;
        }
        route.last = scenarioStops_.size() - 1;
    }
    scenarioPopulation_ = instances.size();
    restartScenarioRoutes(append ? first : 0);
}

void ZombieLayer::restartScenarioRoutes(std::size_t first) {
    if (scenarioRoutes_.empty()) return;
    if (scenarioPopulation_ != instances.size()) throw std::logic_error("Scenario population changed before retry");
    ensureSpatialIndex();
    // Keep the sampled stops across fixed-roster retries. Free every old
    // allocation before planning so each actor's legs are contiguous.
    for (const auto& entry : scenarioRoutes_) if (entry.first>=first) navigation_->reset(entry.first);
    try {
        for (auto& [id, route] : scenarioRoutes_) {
            if (id<first) continue;
            const auto& instance = instances[id];
            if (instance.removed || instance.ragdoll || instance.asset >= assets.size())
                throw std::runtime_error("Cannot preplan scenario route for inactive zombie " + std::to_string(id));
            navigation_->planRoute(id, scenarioStops_.data() + route.first, route.last - route.first + 1);
            route.target = route.first + 1;
            route.finished = route.overridden = route.reverse = false;
            route.travel = {};
            route.groundCache = {};
            route.contactCache = {};
        }
    } catch (...) {
        clearScenarioRoutes();
        throw;
    }
    for (const auto& entry : scenarioRoutes_) {
        if (entry.first<first) continue;
        auto& instance = instances[entry.first];
        instance.chaseNormalization = glm::inverse(instance.restRoot) * instance.restTransform;
        behaviors.remove(entry.first);
    }
}

void ZombieLayer::arriveAtScenarioStop(std::size_t id, ScenarioRoute& route) {
    auto start = route.target;
    if (start == route.last) {
        if (route.mode == ZombieRouteMode::once) {
            route.finished = true;
            navigation_->reset(id);
            stopZombieLocomotion(instances[id]);
            return;
        }
        // The circular closing stop and first stop have the same feet but
        // different waypoint indices. Restart at the beginning of the path.
        if (route.mode == ZombieRouteMode::circular) start = route.first;
        else route.reverse = true;
    } else if (start == route.first) {
        route.reverse = false;
    }
    route.target = route.reverse ? start - 1 : start + 1;
    navigation_->selectLeg(id, scenarioStops_[start], scenarioStops_[route.target]);
    route.travel = {}; // Cached velocities and avoidance maneuvers belong to the previous leg.
}

void ZombieLayer::setSleepTravel(bool enabled, const CollisionWorld& world) {
    if (sleepTravel_ == enabled) return;
    sleepTravel_ = enabled; sleepTravelSeconds_ = 0; sleepTravelThreat_ = false;
    for (auto& [id, route] : scenarioRoutes_) {
        route.travel = {}; route.groundCache = {}; route.contactCache = {};
        if (enabled || route.overridden || instances[id].removed || instances[id].ragdoll || instances[id].falling || instances[id].downed()) continue;
        auto& instance = instances[id];
        auto feet = glm::vec3(instance.restRoot[3]);
        // A sleeper's route may finish under a bridge. Retain the lower
        // support layer instead of snapping an immersed walker onto the deck.
        const float ceiling = world.water().immersion(feet) > 0 ? feet.y + .4f : std::numeric_limits<float>::max();
        if (const auto ground = world.groundAt(feet.x, feet.z, std::numeric_limits<float>::lowest(), ceiling, true)) {
            feet.y = ground->height;
            applyZombieLocomotion(instance, {}, {feet}, 1.2f, 0);
            publishMovement(id, true);
        }
    }
}
bool ZombieLayer::takeSleepTravelThreat() { return std::exchange(sleepTravelThreat_, false); }

void ZombieLayer::updateScenarioRoutes(float seconds, const CollisionWorld& world,const ZombiePlayer& player,
                                      const std::vector<ZombiePlayer>* players,bool advanceLooking) {
    zombie_profile::Timer timer(zombie_profile::Stage::scenarioRoutes);
    zombie_profile::PhaseTimer phase(&zombie_profile::Profile::scenarioSeconds);
    if (scenarioRoutes_.empty()) return;
    if (scenarioPopulation_ != instances.size()) {
        clearScenarioRoutes(); // Bulk population replacement invalidates scenario IDs.
        if (navigation_) navigation_->resetPopulation(instances.size());
        return;
    }
    if (sleepTravel_) {
        sleepTravelSeconds_ += seconds;
        if (sleepTravelSeconds_ < .5f) return;
        const float elapsed = std::exchange(sleepTravelSeconds_, 0.f);
        std::vector<glm::vec3> sleepers;
        if (players) { for (const auto& observer : *players) if (!observer.sleepGuard) sleepers.push_back(observer.feet); }
        else if (!player.sleepGuard) sleepers.push_back(player.feet);
        for (auto& [id, route] : scenarioRoutes_) {
            auto& instance = instances[id];
            if (route.finished || route.overridden || instance.removed || instance.ragdoll ||
                instance.staggered() || instance.falling) continue;
            const auto start = glm::vec3(instance.restRoot[3]);
            auto feet = start;
            float left = elapsed * zombieWaterSpeed(start,world), travel = 0;
            // Spend only the unused part of a coarse update after a turn.
            // Check every traversed segment for sleepers, including the return leg.
            while (left > 0) {
                const auto step = navigation_->advanceSleep(id, feet, left, sleepers, sleepWakeDistanceMeters);
                if (step.nearSleeper) { sleepTravelThreat_ = true; break; }
                feet.x = step.position.x;
                feet.z = step.position.y;
                travel += step.travel;
                if (!step.arrived) break;
                arriveAtScenarioStop(id, route);
                const float remaining = left - step.travel / walkSpeed;
                if (route.finished || remaining >= left) break;
                left = remaining;
            }
            if (feet == start && travel == 0) continue;
            // Accelerated sleep follows coarse path segments without contact queries.
            if (const auto* limits = world.mapLimits()) feet = limits->constrain(feet, ZombieCrowd::bodyRadius);
            if (world.water().surface(feet.x,feet.z)) {
                if (const auto ground = world.groundAt(feet.x,feet.z,std::numeric_limits<float>::lowest(),start.y+.4f,true))
                    feet.y = ground->height;
            }
            applyZombieLocomotion(instance, glm::vec2(feet.x - start.x, feet.z - start.z) / elapsed,
                {feet,travel}, walkSpeed, elapsed);
            if (route.finished) stopZombieLocomotion(instance);
            publishMovement(id, true);
        }
        return;
    }
    for (auto& [id, route] : scenarioRoutes_) {
        auto& instance = instances[id];
        if (route.finished || route.overridden || instance.staggered() || instance.falling) continue;
        const auto beforeTransform = instance.transform;
        const auto beforeRoot = instance.restRoot;
        const auto beforeSeconds = instance.walkSeconds;
        const bool wasWalking = instance.walking, wasRunning = instance.running;
        if (instance.removed || instance.ragdoll || instance.asset >= assets.size()) {
            route.finished = true;
            if (navigation_) navigation_->reset(id);
            stopZombieLocomotion(instance);
        } else {
            auto* behavior = behaviors.find(id);
            if (behavior && behavior->state == ZombieState::looking && advanceLooking &&
                turnZombieToward(instance, behavior->lookDirection, seconds)) {
                behavior->state = ZombieState::idle;
                behavior->idleSinceSeconds = SimulationClock::instance().seconds();
            }
            const bool looking = behavior && behavior->state == ZombieState::looking;
            // Hysteresis leaves a wide full-rate buffer around perception range.
            // Check every player, including observers unrelated to this actor's
            // selected behavior target. No players permits distant travel.
            const float range=route.travel.distant?160.f:200.f;
            const auto near=[&](const ZombiePlayer& observer) {
                const glm::vec2 offset(observer.feet.x-instance.restRoot[3].x,observer.feet.z-instance.restRoot[3].z);
                return !std::isfinite(offset.x) || !std::isfinite(offset.y) || glm::dot(offset,offset)<=range*range;
            };
            bool distant=true;
            if (players) { for (const auto& observer:*players) if (near(observer)) { distant=false;break; } }
            else distant=!near(player);
            if (looking) route.travel={};
            if (!looking && followScenarioRoute(instance, scenarioStops_[route.target].feet, seconds, world,
                    crowd_, id, *navigation_, route.groundCache, route.contactCache, route.travel,
                    distant && distantScenarioTravel_))
                arriveAtScenarioStop(id, route);
        }
        publishMovement(id, beforeTransform != instance.transform, beforeRoot != instance.restRoot,
            wasWalking != instance.walking || wasRunning != instance.running, beforeSeconds != instance.walkSeconds);
    }
}

} // namespace viewer
