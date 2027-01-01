#include "zombie_update_profile.hpp"
#include "zombie_behavior.hpp"
#include "simulation_clock.hpp"
#include "source_id_bits.hpp"
#include "noise.hpp"
#include "vehicle_layer.hpp"
#include "vehicle_radio.hpp"
#include "zombie_chase.hpp"
#include "zombie_attack.hpp"
#include "zombie_melee_attack.hpp"
#include "zombie_layer.hpp"
#include "zombie_trace.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace viewer {
namespace {
constexpr float activationDistance = 100.0f;
constexpr float suspensionDistance = activationDistance * 1.5f;
constexpr float approachDistance = zombieAttackApproachDistance;
constexpr double attackCheckPeriod = .1;
constexpr float walkSpeed = 1.2f;
constexpr float runSpeed = 3.0f;
constexpr double idleLifetime = 10.0;

bool finite(glm::vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
bool investigateNoise(std::size_t id, std::uint64_t sequence) {
    auto value = std::uint64_t(id) * 0x9e3779b97f4a7c15ull + sequence;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
    return ((value ^ (value >> 31)) % 10) == 0; // Stable replay, independent of pool iteration order.
}

void changeState(ZombieBehavior& behavior, ZombieState state, double now) {
    if (behavior.state == state) return;
    behavior.state = state;
    if (state != ZombieState::chasing && state != ZombieState::investigating) behavior.fence = {};
    behavior.radioStopDistance = 0;
    if (state == ZombieState::idle) behavior.idleSinceSeconds = now;
}

void updatePerceptionRange(ZombieBehavior& behavior, float squaredDistance) {
    if (squaredDistance > suspensionDistance * suspensionDistance) {
        behavior.perceptionSuspended = true;
        // A cached clear view must not shorten the approach to the last target.
        // The remembered position survives suspension and the normal pursuit timeout.
        behavior.sight = ZombieSight::none;
    } else if (behavior.perceptionSuspended && squaredDistance <= activationDistance * activationDistance) {
        behavior.perceptionSuspended = false;
        behavior.perception = {}; // Observe immediately on reentry, then stagger normally.
    }
}

bool distantIdle(const ZombieBehavior& behavior, const ZombieInstance& instance, const ZombiePlayer& player) {
    if (behavior.state != ZombieState::idle) return false;
    const auto offset = player.feet - glm::vec3(instance.restRoot[3]);
    return glm::dot(offset, offset) > suspensionDistance * suspensionDistance;
}

glm::vec3 approachDestination(const ZombieBehavior& behavior, glm::vec3 feet, double now) {
    auto target = behavior.target;
    const bool playerVisible = behavior.sight != ZombieSight::none;
    if (playerVisible) {
        // Bridge close-range sight slots using only observed horizontal motion.
        // Bound prediction to 100 ms and retain the recorded floor/jump height.
        const float elapsed = float(std::clamp(now - behavior.targetObservedSeconds, 0.0, .1));
        target.x += behavior.targetVelocity.x * elapsed;
        target.z += behavior.targetVelocity.y * elapsed;
    }
    const float dy = target.y - feet.y;
    if (!playerVisible || std::abs(dy) >= approachDistance) return target;
    const glm::vec2 offset(target.x - feet.x, target.z - feet.z);
    const float distance = glm::length(offset);
    if (distance > 1e-4f) {
        const auto inset = offset / distance * std::min(distance,
            std::sqrt(approachDistance * approachDistance - dy * dy));
        target.x -= inset.x;
        target.z -= inset.y;
    }
    return target;
}

bool attackEligible(ZombieBehavior& behavior, const ZombieInstance& instance, const ZombiePlayer& player,
                    const CollisionWorld& world, double now, ZombieBehaviorStats& stats) {
    if (!zombieInAttackRange(instance, player)) {
        behavior.attackVisible = false;
        behavior.attackClock = {}; // Reentry needs an immediate fresh observation.
        return false;
    }
    if (behavior.attackClock.dueEvery(now, attackCheckPeriod, behavior.zombie)) {
        ++stats.attackChecks;
        behavior.attackVisible = canZombieAttack(instance, player, world, stats.attackRays);
        // A fresh failed close-range observation supersedes old clear sight.
        // Preserve the remembered target, but do not stop short of a player
        // whom a door now hides just because normal perception isn't due yet.
        if (!behavior.attackVisible) behavior.sight = ZombieSight::none;
    }
    return behavior.attackVisible;
}

struct Observation {
    ZombieObservation view;
    float squaredDistance;
};

Observation chooseObservation(const ZombieBehavior& behavior, const ZombieInstance& instance,
                              ZombiePlayer& player, const std::vector<ZombiePlayer>* players,
                              const CollisionWorld& world, std::size_t& rays) {
    auto* trace = ZombieTrace::active;
    const auto feet = glm::vec3(instance.restRoot[3]);
    const bool pursuing = behavior.state == ZombieState::chasing || behavior.state == ZombieState::attacking;
    const auto sample = [&](const ZombiePlayer& candidate) {
        const auto delta = candidate.feet - feet;
        const float squaredDistance = glm::dot(delta, delta);
        const bool retained = candidate.id == behavior.targetPlayer;
        const bool tracking = pursuing && retained && squaredDistance <= suspensionDistance * suspensionDistance;
        const auto view = observeZombiePlayer(instance, candidate, world, squaredDistance, tracking, rays);
        return Observation{view, squaredDistance};
    };
    if (!players || behavior.lunge.phase != ZombieLunge::Phase::ready) {
        const auto result = sample(player);
        if (trace) trace->selected = trace->probe;
        return result;
    }

    // Prefer a reliable view over a lone glimpse. Retain the current player
    // within each class, then prefer the nearest visible alternative.
    if (trace) trace->selected = {};
    Observation best{};
    int priority = 0;
    for (const auto& candidate : *players) {
        const auto result = sample(candidate);
        if (!result.view.clear) {
            if (trace && !priority && candidate.id == player.id) trace->selected = trace->probe;
            continue;
        }
        const int rank = (result.view.reliable(result.squaredDistance) ? 3 : 1) +
                         (candidate.id == behavior.targetPlayer);
        if (rank < priority || (rank == priority && result.squaredDistance >= best.squaredDistance)) continue;
        player = candidate;
        best = result;
        priority = rank;
        if (trace) trace->selected = trace->probe;
        if (rank == 4) break;
    }
    return best;
}

void observePlayer(ZombieBehavior& behavior, ZombieInstance& instance, ZombiePlayer& player,
                   const std::vector<ZombiePlayer>* players, const CollisionWorld& world, double now,
                   ZombieBehaviorStats& stats, ZombieHouseInvestigation& houses) {
    ++stats.perceptionChecks;
    const auto [view, squaredDistance] = chooseObservation(behavior, instance, player, players, world, stats.sightRays);
    // A disconnect behind cover supplies no new visual evidence. Keep moving
    // toward the old sighting until timeout or a visible replacement.
    if (behavior.targetPlayer != player.id && (view.clear || behavior.state != ZombieState::chasing)) {
        if (view.clear) behavior.fence = {};
        behavior.awareness = {};
        behavior.attackClock = {};
        behavior.attackVisible = false;
        behavior.holdingAttackPosition = false;
        behavior.vehicle = {};
        behavior.flanking.cancel();
        if (behavior.state == ZombieState::chasing) changeState(behavior, ZombieState::investigating, now);
        behavior.targetPlayer = player.id;
    }

    const bool pursuing = behavior.state == ZombieState::chasing || behavior.state == ZombieState::attacking;
    auto& awareness = behavior.awareness;
    awareness.observe(view, squaredDistance, now, pursuing);
    behavior.sight = ZombieSight::none;
    if (behavior.state == ZombieState::hiding) {
        // Undiscovered ambushers never walk out to investigate.
        if (view.sight != ZombieSight::full || !awareness.recognized()) return;
    }
    if (!view.reliable(squaredDistance) || !awareness.investigating()) {
        if (view.clear && awareness.alert() &&
            (behavior.state == ZombieState::idle || behavior.state == ZombieState::looking)) {
            const auto delta = player.feet - glm::vec3(instance.restRoot[3]);
            const glm::vec2 heading(delta.x, delta.z);
            if (glm::dot(heading, heading) > 1e-8f) {
                behavior.lookDirection = glm::normalize(heading);
                changeState(behavior, ZombieState::looking, now);
            }
        }
        return;
    }

    if (behavior.state == ZombieState::searching) {
        houses.erase(behavior.zombie);
        changeState(behavior, ZombieState::investigating, now);
    }
    behavior.radioStopDistance = 0;
    behavior.sight = view.sight;
    behavior.target = player.feet;
    behavior.targetVelocity = {player.velocity.x, player.velocity.z};
    behavior.targetObservedSeconds = now;
    if (awareness.recognized() && !pursuing) {
        changeState(behavior, ZombieState::chasing, now);
        ++instance.chaseRevision;
        instance.chaseSeconds = now;
        if (zombie_profile::activeProfile) ++zombie_profile::activeProfile->chaseStarts;
    } else if (behavior.state == ZombieState::idle || behavior.state == ZombieState::looking) {
        changeState(behavior, ZombieState::investigating, now);
    }
}

bool stepBehavior(ZombieBehavior& behavior, ZombieInstance& instance, const AnimatedModel& asset,
                  ZombiePlayer player, const CollisionWorld& world,
                  float seconds, double now, double animationSeconds,
                  bool staggerPerception, ZombieBehaviorStats& stats, ZombieCrowd& crowd,
                  ZombieHouseInvestigation& houses, const ZombieBehaviorPool& neighbors,
                  const std::vector<ZombiePlayer>* players,
                  bool scenarioFallback, std::vector<ZombieAttackHit>& hits, std::vector<NoiseEvent>& noises) {
    if (behavior.lunge.phase == ZombieLunge::Phase::ready) behavior.doorContact.reset();
    if (behavior.state == ZombieState::midnight) {
        stopZombieLocomotion(instance);
        return true; // No perception, hearing-driven turns, attacks or travel before midnight.
    }
    if (behavior.state == ZombieState::hiding && glm::dot(behavior.lookDirection, behavior.lookDirection) > 0 &&
        turnZombieToward(instance, behavior.lookDirection, seconds)) behavior.lookDirection = glm::vec2(0);
    if (behavior.state == ZombieState::looking && turnZombieToward(instance, behavior.lookDirection, seconds) &&
        !behavior.awareness.alert())
        changeState(behavior, ZombieState::idle, now);
    const auto offset = player.feet - glm::vec3(instance.restRoot[3]);
    const float squaredDistance = glm::dot(offset, offset);
    float scheduleDistance = squaredDistance;
    if (players) for (const auto& p : *players) {
        const auto d = p.feet - glm::vec3(instance.restRoot[3]);
        scheduleDistance = std::min(scheduleDistance, glm::dot(d, d));
    }
    updatePerceptionRange(behavior, scheduleDistance);
    const bool observed = !behavior.perceptionSuspended &&
        (!staggerPerception || behavior.perception.due(now, scheduleDistance, behavior.zombie));
    auto* trace = ZombieTrace::active;
    const auto chaseBeforeSight = instance.chaseRevision;
    if (observed) observePlayer(behavior, instance, player, players, world, now, stats, houses);
    else if (behavior.perceptionSuspended) behavior.awareness.observe({}, scheduleDistance, now, true);
    // Loss of contact is timed independently of the staggered sample clock.
    if (behavior.state == ZombieState::chasing && behavior.sight == ZombieSight::none &&
        now - behavior.targetObservedSeconds >= 3.) {
        behavior.flanking.cancel();
        changeState(behavior, ZombieState::investigating, now);
    }
    if (trace && observed)
        trace->record(behavior, instance.chaseRevision != chaseBeforeSight ? ZombieTrace::Event::chase :
                      ZombieTrace::Event::sight, &player, &trace->selected);
    if (behavior.state == ZombieState::hiding) {
        stopZombieLocomotion(instance);
        return true; // Partial sightings never make an ambusher investigate.
    }
    if (behavior.state == ZombieState::idle || behavior.state == ZombieState::looking) {
        // An idle observation does not own a movement target. Keep an initial
        // scenario route resident until perception supplies a gameplay goal.
        if (scenarioFallback) return false;
        stopZombieLocomotion(instance);
        return false;
    }

    const auto movingTarget = [&] {
        return behavior.sight != ZombieSight::none && glm::dot(behavior.targetVelocity, behavior.targetVelocity) > .01f;
    };
    const auto holdAttackPosition = [&](bool eligible) {
        const auto delta = player.feet - glm::vec3(instance.restRoot[3]);
        const float reach = (behavior.holdingAttackPosition ? zombieAttackResumeDistance : approachDistance) + .0001f;
        behavior.holdingAttackPosition = eligible && glm::dot(delta, delta) <= reach * reach;
        return behavior.holdingAttackPosition && !movingTarget();
    };
    const auto beginAttack = [&](const glm::vec3* window = nullptr) {
        const bool started = window || hasZombieMeleeAttack(asset) ?
            beginZombieMeleeAttack(behavior.lunge, instance, asset, player, now, window) :
            beginZombieLunge(behavior.lunge, instance, player, now);
        if (started) {
            behavior.holdingAttackPosition = true;
            behavior.flanking.cancel();
            changeState(behavior, ZombieState::attacking, now);
        }
        return started;
    };
    const auto beginCloseAttack = [&](bool eligible) {
        if (!eligible) return false;
        const auto delta = player.feet - glm::vec3(instance.restRoot[3]);
        const glm::vec2 horizontal(delta.x, delta.z);
        const glm::vec2 velocity(player.velocity.x, player.velocity.z);
        float reach = behavior.holdingAttackPosition ? zombieAttackResumeDistance : approachDistance;
        const float speed = behavior.state == ZombieState::chasing ? runSpeed : walkSpeed;
        // A receding player matching pursuit speed will never enter the exact
        // stopping distance. Commit within existing attack eligibility instead.
        if (glm::dot(velocity, horizontal) >= (speed - .1f) * glm::length(horizontal))
            reach = zombieAttackDistance;
        reach += .0001f;
        return glm::dot(delta, delta) <= reach * reach && beginAttack();
    };
    const auto stepAttack = [&] {
        const bool trackingWindow = behavior.lunge.targetsWindow && behavior.sight != ZombieSight::none;
        if (behavior.lunge.animated)
            stepZombieMeleeAttack(behavior.lunge, instance, asset, world, behavior.zombie,
                players ? players->data() : &player, players ? players->size() : 1,
                seconds, now, hits, stats.attackRays, &noises);
        else stepZombieLunge(behavior.lunge, instance, world, crowd, behavior.zombie,
                players ? players->data() : &player, players ? players->size() : 1,
                seconds, now, hits, stats.attackRays, &noises);
        if (behavior.lunge.phase == ZombieLunge::Phase::ready && behavior.state == ZombieState::attacking)
            changeState(behavior, trackingWindow || behavior.sight == ZombieSight::full ?
                        ZombieState::chasing : ZombieState::investigating, now);
    };
    auto feet = glm::vec3(instance.restRoot[3]);
    // A seated player's feet can be well behind the obstacle. A window
    // controls when to swing, never how far an actual hit can reach.
    const bool seated = player.cabinCar && asset.attackLeftClip && asset.attackRightClip;
    if (seated) {
        behavior.attackClock = {};
        behavior.attackVisible = false;
    }
    const bool eligible = !seated && attackEligible(behavior, instance, player, world, now, stats);
    if (behavior.lunge.phase != ZombieLunge::Phase::ready) {
        behavior.flanking.cancel();
        // Range and visibility gate starting a swing, not finishing it. Contact
        // checks still decide damage when a player dodges or closes a door.
        stepAttack();
        return true;
    }
    if (behavior.state == ZombieState::attacking)
        changeState(behavior, behavior.sight == ZombieSight::full ? ZombieState::chasing : ZombieState::investigating, now);
    std::optional<glm::vec3> window;
    if (seated || behavior.vehicle.car != SIZE_MAX) {
        window = zombieWindowDestination(behavior, feet, player, world, neighbors, now);
        if (window) {
            behavior.flanking.cancel();
            behavior.fence = {};
            if (atZombieWindow(behavior.vehicle,feet)) {
                const auto point = behavior.vehicle.aim;
                const auto toward = (behavior.sight == ZombieSight::none ? behavior.target : point) - feet;
                if (turnZombieToward(instance, {toward.x,toward.z}, seconds) &&
                    behavior.sight != ZombieSight::none && beginAttack(&point)) stepAttack();
                return true;
            }
        }
    }
    if (beginCloseAttack(eligible)) {
        stepAttack();
        return true;
    }
    if (holdAttackPosition(eligible)) {
        behavior.flanking.cancel();
        behavior.fence = {};
        stopZombieLocomotion(instance);
        return true;
    }

    if (behavior.radioStopDistance > 0) {
        behavior.fence = {};
        const glm::vec2 toward(behavior.target.x - feet.x, behavior.target.z - feet.z);
        const float distance = glm::length(toward);
        if (distance <= behavior.radioStopDistance) {
            if (distance > 1e-4f) turnZombieToward(instance, toward / distance, seconds);
            else stopZombieLocomotion(instance);
            return true;
        }
    }
    const bool searching = behavior.state == ZombieState::searching;
    const bool houseRoute = !window && (searching || houses.prepare(behavior, feet));
    const auto street = houseRoute ? houses.streetApproach(behavior.zombie) : std::nullopt;
    auto detour = window;
    auto& doorContact = behavior.doorContact;
    bool arrived;
    if (!window && (!houseRoute || street)) {
        if (behavior.fence.active() && behavior.state == ZombieState::chasing &&
            behavior.sight == ZombieSight::none && now - behavior.targetObservedSeconds >= 1.4) {
            // Running along a panel can turn the player out of the sight
            // cone. Look back at the last observation before losing pursuit.
            turnZombieToward(instance, {behavior.target.x - feet.x, behavior.target.z - feet.z}, seconds);
            return true;
        }
        if (!behavior.radioStopDistance) {
            const auto fence = zombieFenceDestination(behavior, feet, street.value_or(behavior.target), world, crowd, seconds);
            if (fence.disengage) {
                changeState(behavior, ZombieState::idle, now);
                stopZombieLocomotion(instance);
                return true;
            }
            detour = fence.waypoint;
        }
    } else behavior.fence = {};
    const auto recovery = recoverInvestigation(behavior, instance, now, seconds, world, crowd);
    if (recovery == InvestigationStep::finished) {
        changeState(behavior, ZombieState::idle, now);
        stopZombieLocomotion(instance);
    }
    if (recovery != InvestigationStep::proceed) return true;
    if (houseRoute && !detour) {
        behavior.flanking.cancel();
        arrived = searching ? houses.stepSearch(behavior, instance, seconds, now, world, crowd, doorContact, &asset) :
                              houses.move(behavior, instance, seconds, world, crowd, &doorContact, &asset);
    } else {
        const float speed = behavior.state == ZombieState::chasing ? runSpeed : walkSpeed;
        if (detour) behavior.flanking.cancel();
        else detour = zombieFlankDestination(behavior, instance, world, seconds, now);
        const auto destination = detour.value_or(approachDestination(behavior, feet, now));
        arrived = moveZombieToward(instance, asset, destination, speed, seconds, world, animationSeconds, &crowd,
                                  behavior.zombie, &behavior.groundCache, &behavior.contactCache, &doorContact);
        if (doorContact) behavior.fence = {};
    }
    if (instance.falling) return true;
    feet = glm::vec3(instance.restRoot[3]);
    // Sliding along the side of a car can leave a blocked pursuer looking
    // parallel to the window. Look back at the remembered position.
    if (seated && !houseRoute && !behavior.radioStopDistance && !instance.walking && !doorContact &&
        behavior.sight == ZombieSight::none && behavior.targetPlayer == player.id &&
        glm::distance(behavior.target,feet) < 3.f) {
        const auto look = behavior.target - feet;
        turnZombieToward(instance, {look.x,look.z}, seconds);
    }
    if (doorContact && beginZombieDoorAttack(behavior.lunge, instance, asset, *doorContact, now)) {
        behavior.flanking.cancel();
        // Retain the movement state and house route. After recovery/cooldown,
        // another ordinary move either encounters the panel again or passes it.
        stopZombieLocomotion(instance);
    } else {
        const bool eligibleAfterMove = !seated && attackEligible(behavior, instance, player, world, now, stats);
        if (beginCloseAttack(eligibleAfterMove) || holdAttackPosition(eligibleAfterMove))
            stopZombieLocomotion(instance);
        else if (!detour && arrived && !movingTarget() && (houseRoute || behavior.sight != ZombieSight::none ||
                 glm::length(glm::vec2(behavior.target.x - feet.x, behavior.target.z - feet.z)) <= 1e-4f)) {
            if (searching || !houses.beginSearch(behavior, instance, now))
                changeState(behavior, ZombieState::idle, now);
            stopZombieLocomotion(instance);
        }
    }
    return true;
}

}

ZombieBehavior& ZombieBehaviorPool::create(std::size_t zombie, double now, glm::vec3 feet) {
    if (auto* existing = find(zombie)) return *existing;
    if (zombie == std::numeric_limits<std::size_t>::max())
        throw std::length_error("Zombie behavior ID exceeds spatial-index capacity");
    hearingIndex_.growPopulation(zombie + 1);
    entries_.push_back({zombie, ZombieState::idle, now, now, glm::vec3(0)});
    try {
        indices_.emplace(zombie, entries_.size() - 1);
        hearingIndex_.update(zombie, feet);
    } catch (...) {
        hearingIndex_.erase(zombie);
        indices_.erase(zombie);
        entries_.pop_back();
        throw;
    }
    return entries_.back();
}

bool ZombieBehaviorPool::remove(std::size_t zombie) {
    const auto found = indices_.find(zombie);
    if (found == indices_.end()) return false;
    if (auto* trace = ZombieTrace::active) trace->record(entries_[found->second], ZombieTrace::Event::removed);
    hearingIndex_.erase(zombie);
    const auto index = found->second;
    if (index != entries_.size() - 1) {
        entries_[index] = std::move(entries_.back());
        indices_.at(entries_[index].zombie) = index;
    }
    entries_.pop_back();
    indices_.erase(found);
    return true;
}

bool ZombieBehaviorPool::contains(std::size_t zombie) const {
    return indices_.find(zombie) != indices_.end();
}

ZombieBehavior* ZombieBehaviorPool::find(std::size_t zombie) {
    const auto found = indices_.find(zombie);
    return found == indices_.end() ? nullptr : &entries_[found->second];
}

const ZombieBehavior* ZombieBehaviorPool::find(std::size_t zombie) const {
    const auto found = indices_.find(zombie);
    return found == indices_.end() ? nullptr : &entries_[found->second];
}

void ZombieBehaviorPool::query(glm::vec3 center, double radius, std::vector<std::size_t>& candidates) const {
    hearingIndex_.query(center, radius, candidates);
}

bool zombiePlayerInFov(glm::vec3 feet, glm::vec3 forward, glm::vec3 playerFeet) {
    if (!finite(feet) || !finite(forward) || !finite(playerFeet)) return false;
    const glm::vec2 offset(playerFeet.x - feet.x, playerFeet.z - feet.z);
    const glm::vec2 facing(forward.x, forward.z);
    const float squaredDistance = glm::dot(offset, offset);
    if (squaredDistance < 1e-8f) return true;
    const float squaredFacing = glm::dot(facing, facing);
    if (squaredFacing < 1e-8f) return false;
    // cos(50 degrees): a total 100-degree horizontal cone, including edges.
    return glm::dot(offset, facing) >= 0.64278761f * std::sqrt(squaredDistance * squaredFacing) - 1e-5f;
}

void ZombieLayer::chase(float seconds, glm::vec3 target, const CollisionWorld& world,
                       double animationSeconds) {
    updateBehavior(seconds, ZombiePlayer{target}, world, animationSeconds);
}

void ZombieLayer::setPerceptionStaggering(bool enabled) {
    staggerPerception_ = enabled;
    for (const auto& entry : behaviors.entries()) behaviors.find(entry.zombie)->perception = {};
}

void ZombieLayer::setPerceptionEnabled(bool enabled) {
    if (perceptionEnabled_ == enabled) return;
    perceptionEnabled_ = enabled;
    behaviorStats_ = {};
    attackHits_.clear();
    if (enabled) return;
    for (const auto& entry : behaviors.entries()) {
        if (entry.zombie >= instances.size()) continue;
        auto& instance = instances[entry.zombie];
        if (instance.removed || instance.ragdoll) continue;
        if (instance.walking || instance.attackClip) markRenderChanged(entry.zombie, false);
        if (instance.attackClip) stopLivingRig(entry.zombie);
        instance.attackClip = 0;
        stopZombieLocomotion(instance);
    }
    behaviors = ZombieBehaviorPool{};
    behaviorOrder_.clear();
    houseInvestigations_.clear();
}

void ZombieLayer::recordReaction(std::size_t id, double now, bool chase) {
    if (reactionEvents_.size() == 256) reactionEvents_.pop_front();
    reactionEvents_.push_back({id, glm::vec3(instances[id].restRoot[3]) + glm::vec3(0, 1.5f, 0), now, chase});
}
std::vector<ZombieReactionEvent> ZombieLayer::takeReactionEvents() {
    std::vector<ZombieReactionEvent> result(reactionEvents_.begin(), reactionEvents_.end());
    reactionEvents_.clear();
    return result;
}

void ZombieLayer::reactToDamage(std::size_t id, glm::vec3 incomingDirection) {
    // Damage permanently releases midnight dormancy, including while AI is
    // disabled or the actor has no active behavior entry.
    const auto policy = interiorBehaviors_.find(id);
    if (policy != interiorBehaviors_.end() && policy->second.state == ZombieState::midnight)
        interiorBehaviors_.erase(policy);
    if (!perceptionEnabled_) return;
    ensureSpatialIndex();
    const double now = SimulationClock::instance().seconds();
    auto* behavior = behaviors.find(id);
    if (!behavior) {
        behavior = &createBehavior(id, now);
        auto& instance = instances[id];
        instance.chaseNormalization = glm::inverse(instance.restRoot) * instance.restTransform;
        updateSpatialMembership(id);
    }
    if (behavior->state == ZombieState::midnight) {
        changeState(*behavior, ZombieState::idle, now);
        behavior->perception = {}; // The awakened actor observes normally.
    }
    if (behavior->state != ZombieState::idle) return;
    const glm::vec2 towardSource(-incomingDirection.x, -incomingDirection.z);
    const float length = glm::length(towardSource);
    if (length < 1e-4f) return; // A vertical hit wakes dormancy without inventing a heading.
    behavior->lookDirection = towardSource / length;
    changeState(*behavior, ZombieState::looking, now);
}

void ZombieLayer::interruptForStagger(std::size_t id, std::optional<std::uint32_t> attacker, glm::vec3 impulse) {
    auto& instance = instances[id];
    instance.attackClip = 0;
    instance.attackSeconds = 0;
    stopZombieLocomotion(instance);
    instance.running = false;

    // A hook's impulse can point sideways. Remember the actual striker's last
    // position, then require a fresh observation before committing another hit.
    const auto source = std::find_if(collisionPlayers_.begin(), collisionPlayers_.end(),
        [attacker](const ZombiePlayer& player) { return player.id == attacker; });
    const auto feet = glm::vec3(instance.restRoot[3]);
    reactToDamage(id, source != collisionPlayers_.end() ? feet - source->feet : impulse);
    if (!perceptionEnabled_) return;
    const double now = SimulationClock::instance().seconds();
    auto& behavior = *behaviors.find(id);
    const bool nextRight = behavior.lunge.nextRight;
    behavior.lunge = {};
    behavior.lunge.nextRight = nextRight;
    behavior.holdingAttackPosition = behavior.attackVisible = false;
    behavior.attackClock = {};
    behavior.perception = {};
    behavior.sight = ZombieSight::none;
    behavior.flanking.cancel();
    behavior.fence = {};
    behavior.investigation = {};
    if (behavior.state == ZombieState::attacking) changeState(behavior, ZombieState::chasing, now);
    if (source == collisionPlayers_.end()) return;

    if (behavior.targetPlayer != *attacker) behavior.awareness = {};
    behavior.targetPlayer = *attacker;
    behavior.radioStopDistance = 0;
    behavior.target = source->feet;
    behavior.targetVelocity = {};
    behavior.targetObservedSeconds = now;
    const glm::vec2 towardPlayer(source->feet.x - feet.x, source->feet.z - feet.z);
    if (glm::length(towardPlayer) >= 1e-4f) behavior.lookDirection = glm::normalize(towardPlayer);
    if (!zombiePlayerInFov(feet, glm::vec3(instance.restRoot[2]), source->feet))
        changeState(behavior, ZombieState::looking, now);
    if (auto* trace = ZombieTrace::active) trace->record(behavior, ZombieTrace::Event::damage, &*source);
}

void ZombieLayer::makeNoise(glm::vec3 position, float decibels) {
    makeNoise({position, decibels});
}
void ZombieLayer::makeNoise(const NoiseEvent& noise) {
    if (noise.audience != NoiseAudience::everyone) return;
    const auto position = noise.position;
    const auto decibels = noise.decibels;
    if (!perceptionEnabled_ || !finite(position) || !std::isfinite(decibels)) return;
    const double now = SimulationClock::instance().seconds();
    if (decibels < zombieHearingThresholdDecibels) return;
    const auto sequence = ++noiseSequence_;
    // Expand by one threshold ULP: noiseLevelAt returns float and may round a
    // value just below the threshold up. The original level test remains final.
    const float threshold = std::nextafter(zombieHearingThresholdDecibels, -std::numeric_limits<float>::infinity());
    const double radius = std::pow(10.0, (static_cast<double>(decibels) - threshold) / 20.0);
    behaviors.query(position, radius, spatialCandidates_);
    behaviorStats_.hearingCandidates += spatialCandidates_.size();
    for (const auto id : spatialCandidates_) {
        auto* behavior = behaviors.find(id);
        if (!behavior || id >= instances.size()) continue;
        const bool hiding = behavior->state == ZombieState::hiding;
        const bool following = (behavior->state == ZombieState::houseInvestigating ||
                                behavior->state == ZombieState::searching) && behavior->sight == ZombieSight::none;
        const bool stalled = (behavior->state == ZombieState::investigating ||
                              behavior->state == ZombieState::houseInvestigating) &&
            behavior->sight == ZombieSight::none && !behavior->radioStopDistance &&
            behavior->lunge.phase == ZombieLunge::Phase::ready && now - behavior->targetObservedSeconds >= 3. &&
            (behavior->fence.active() || behavior->investigation.stalled(now));
        if (behavior->state != ZombieState::idle && !hiding && !following && !stalled) continue;
        if (hiding && glm::dot(behavior->lookDirection, behavior->lookDirection) > 0) continue;
        auto& instance = instances[id];
        if (instance.removed || instance.ragdoll || instance.asset >= assets.size()) continue;
        const auto feet = glm::vec3(instance.restRoot[3]);
        if (noiseLevelAt({position, decibels}, feet) < zombieHearingThresholdDecibels) continue;
        if (following && houseInvestigations_.followNoise(*behavior, feet, position, now)) {
            if (auto* trace = ZombieTrace::active) trace->record(*behavior, ZombieTrace::Event::follow, nullptr, nullptr, &noise);
            continue; // Updating a trail does not replay the initial hearing reaction.
        }
        if (following && !stalled) continue;
        const glm::vec2 offset(position.x - feet.x, position.z - feet.z);
        const float distance = glm::length(offset);
        const bool investigate = !hiding && investigateNoise(id, sequence);
        if (!std::isfinite(distance) || (distance < 1e-4f && !investigate)) continue;
        // A sound directly above/below has no turn direction, but can still
        // trigger a route through the house's staircase graph.
        behavior->lookDirection = distance >= 1e-4f ? offset / distance : glm::vec2(0);
        if (!hiding) {
            if (investigate) {
                behavior->fence = {};
                if (glm::distance(position, behavior->target) > 1.f) behavior->investigation = {};
                behavior->target = position;
                behavior->targetVelocity = glm::vec2(0);
                behavior->targetObservedSeconds = now;
                changeState(*behavior, ZombieState::investigating, now);
                houseInvestigations_.prepare(*behavior, feet);
            } else changeState(*behavior, ZombieState::looking, now);
        }
        reactToNoise(id, now);
        if (auto* trace = ZombieTrace::active) trace->record(*behavior, ZombieTrace::Event::heard, nullptr, nullptr, &noise);
    }
}

void ZombieLayer::reactToNoise(std::size_t id, double now) {
    auto& instance = instances[id];
    ++instance.heardNoiseRevision;
    instance.heardNoiseSeconds = now;
    recordReaction(id, now, false);
    if (instance.walking) markRenderChanged(id, false);
    stopZombieLocomotion(instance);
}

void ZombieLayer::listenForCarRadios(const VehicleLayer& cars, double now) {
    // Include parked cars. The local listener's four playback slots have no
    // bearing on which radios reach the simulation's hearing grid.
    for (std::size_t car = 0; car < cars.count(); ++car) {
        if (!cars.radioOn(car)) continue;
        const auto pose = cars.pose(car);
        const auto source = carRadioSource(cars.config(car), pose);
        const auto& box = pose.chassis;
        const float stopDistance = glm::length(glm::vec2(box.halfExtents.x, box.halfExtents.z)) +
                                   ZombieCrowd::bodyRadius;
        const float range = source.range();
        behaviors.query(source.position, range, spatialCandidates_);
        behaviorStats_.hearingCandidates += spatialCandidates_.size();
        for (const auto id : spatialCandidates_) {
            if (id >= instances.size() || (sleepTravel_ && scenarioDestination(id))) continue;
            auto& behavior = *behaviors.find(id);
            if (behavior.state != ZombieState::idle && !behavior.radioStopDistance) continue;
            const auto& instance = instances[id];
            if (instance.removed || instance.ragdoll || instance.staggered() || instance.asset >= assets.size()) continue;
            const auto feet = glm::vec3(instance.restRoot[3]);
            if (glm::distance(feet, source.position) >= range) continue;
            // Choose the closest audible car. Refresh a moving target without
            // replaying the initial reaction on every hearing check.
            if (behavior.radioStopDistance && behavior.targetObservedSeconds == now &&
                glm::distance(feet, behavior.target) <= glm::distance(feet, box.center)) continue;
            if (!behavior.radioStopDistance) reactToNoise(id, now);
            changeState(behavior, ZombieState::investigating, now);
            behavior.target = box.center;
            behavior.targetVelocity = {};
            behavior.targetObservedSeconds = now;
            // Stop around the body instead of walking into the dashboard.
            behavior.radioStopDistance = stopDistance;
            if (auto* trace = ZombieTrace::active) trace->record(behavior, ZombieTrace::Event::radio);
        }
    }
}

void ZombieLayer::updateBehavior(float seconds, const ZombiePlayer& player,
                                const CollisionWorld& world, double animationSeconds) {
    updateBehaviorImpl(seconds, player, world, animationSeconds, nullptr);
}
void ZombieLayer::updateBehaviorForPlayers(float seconds, const std::vector<ZombiePlayer>& players,
                                         const CollisionWorld& world, double animationSeconds) {
    updateBehaviorImpl(seconds, players.empty() ? ZombiePlayer{} : players.front(), world, animationSeconds, &players);
}
void ZombieLayer::updateBehaviorImpl(float seconds, const ZombiePlayer& player,
                                    const CollisionWorld& world, double animationSeconds,
                                    const std::vector<ZombiePlayer>* players) {
    zombie_profile::Timer timer(zombie_profile::Stage::behaviorDispatch);
    zombie_profile::PhaseTimer phase(&zombie_profile::Profile::behaviorSeconds);
    attackHits_.clear();
    attackNoises_.clear();
    if (!std::isfinite(seconds) || seconds <= 0) return;
    if (players) collisionPlayers_ = *players;
    else collisionPlayers_.assign(1, player);
    for (auto& saved : collisionPlayers_) saved.rigSight = nullptr;
    crowd_.beginStep(seconds);
    advanceFalls(seconds, world);
    advanceStaggers(seconds, world, animationSeconds);
    if (!perceptionEnabled_) {
        behaviorStats_ = {};
        if (!scenarioRoutes_.empty()) {
            ensureSpatialIndex();
            phase.finish();
            updateScenarioRoutes(seconds, world, player, players);
        }
        return; // No nearby-player queries or behavior creation in this mode.
    }
    if (!finite(player.feet) || !finite(player.velocity) ||
        !std::isfinite(player.eyeHeight) || !std::isfinite(player.height) ||
        !std::isfinite(player.radius) || player.radius <= 0 ||
        player.eyeHeight <= 0 || player.height < player.eyeHeight) return;
    if (players) {
        for (const auto& p : *players)
            if (!finite(p.feet) || !finite(p.velocity) || !std::isfinite(p.radius) || p.radius <= 0 ||
                !std::isfinite(p.eyeHeight) || !std::isfinite(p.height) ||
                p.eyeHeight <= 0 || p.height < p.eyeHeight) return;
    }
    const double now = SimulationClock::instance().seconds();
    houseInvestigations_.updatePlayers(player, players);
    behaviorStats_ = {};
    ensureSpatialIndex();
    if (players && players->empty()) {
        for (const auto& entry : behaviors.entries()) {
            auto& behavior = *behaviors.find(entry.zombie);
            wakeInteriorBehavior(behavior, now);
            behavior.awareness = {};
            behavior.sight = ZombieSight::none;
            behavior.holdingAttackPosition = false;
            behavior.doorContact.reset();
            behavior.flanking.cancel();
            if (behavior.lunge.phase == ZombieLunge::Phase::ready) continue;
            if (entry.zombie < instances.size()) {
                cancelZombieLunge(behavior.lunge, now, &instances[entry.zombie]);
                stopLivingRig(entry.zombie);
                stopZombieLocomotion(instances[entry.zombie]);
                markRenderChanged(entry.zombie, false);
            }
            changeState(behavior, ZombieState::idle, now);
            behavior.attackVisible = false;
            behavior.attackClock = {};
        }
        phase.finish();
        updateScenarioRoutes(seconds, world, player, players, true);
        return;
    }
    // The small expansion keeps the broad phase conservative around float
    // distance rounding. Activation still uses the original exact predicate.
    constexpr double searchRadius = activationDistance + .0001;
    if (players) {
        // The list already includes the primary player. Combine overlapping
        // buckets once per update and keep creation in stable source order.
        activationBits_.assign(source_id_bits::wordCount(spatialIndex_.population()), 0);
        for (const auto& p : *players)
            spatialIndex_.visitQueryBuckets(p.feet, searchRadius, [&](const auto& bucket) {
                for (const auto id : bucket) source_id_bits::mark(activationBits_, id);
            });
        spatialCandidates_.clear();
        source_id_bits::forEach(activationBits_, [&](std::size_t id) { spatialCandidates_.push_back(id); });
    }
    const auto& candidates = players ? spatialCandidates_ : spatialIndex_.activationCandidates(player.feet, searchRadius);
    behaviorStats_.activationCandidates = candidates.size();
    for (const auto id : candidates) {
        auto& instance = instances[id];
        if (sleepTravel_ && scenarioDestination(id)) continue;
        if (instance.removed || instance.ragdoll || instance.asset >= assets.size() || behaviors.contains(id)) continue;
        const auto close = [&](const ZombiePlayer& p) {
            const auto offset = p.feet - glm::vec3(instance.restRoot[3]);
            return glm::dot(offset, offset) <= activationDistance * activationDistance;
        };
        if (players ? std::any_of(players->begin(), players->end(), close) : close(player)) {
            createBehavior(id, now);
            instance.chaseNormalization = glm::inverse(instance.restRoot) * instance.restTransform;
        }
    }

    // Refresh once per simulated second, after newly active listeners have
    // joined the hearing grid. A missed refresh releases the old target.
    const bool checkRadios = now >= nextRadioCheckSeconds_ && !behaviors.entries().empty();
    if (checkRadios) {
        nextRadioCheckSeconds_ = now + 1;
        if (const auto* cars = world.vehicles()) listenForCarRadios(*cars, now);
    }

    // Creation precedes expiration: a removed idle member stays absent for
    // this step and can be recreated in idle on the next nearby-player step.
    // Pool swap removal must not change collision priority. Reuse the scratch
    // storage and sort only active IDs, never scan the full city population.
    behaviorOrder_.clear();
    for (const auto& entry : behaviors.entries()) behaviorOrder_.push_back(entry.zombie);
    std::sort(behaviorOrder_.begin(), behaviorOrder_.end());
    for (const auto id : behaviorOrder_) {
        auto& behavior = *behaviors.find(id);
        const auto previousState = behavior.state;
        const bool suspended = behavior.perceptionSuspended;
        if (checkRadios && behavior.radioStopDistance && behavior.targetObservedSeconds < now)
            changeState(behavior, ZombieState::idle, now);
        if (id < instances.size() && (instances[id].staggered() || instances[id].falling)) continue;
        if (sleepTravel_ && scenarioDestination(id)) continue;
        const bool scenarioFallback = scenarioDestination(id) && !scenarioFinished(id);
        const bool wasWalking = id < instances.size() && instances[id].walking;
        if (id >= instances.size() || instances[id].removed || instances[id].ragdoll || instances[id].asset >= assets.size() ||
            (behavior.state == ZombieState::idle && behavior.awareness.level == 0 && now - behavior.idleSinceSeconds >= idleLifetime)) {
            if (!scenarioFallback) {
                if (id < instances.size()) stopZombieLocomotion(instances[id]);
                if (wasWalking) markRenderChanged(id, false);
            }
            houseInvestigations_.erase(id);
            behaviors.remove(id);
            continue;
        }
        auto& instance = instances[id];
        wakeInteriorBehavior(behavior, now);
        const auto previousAttackClip = instance.attackClip;
        const auto previousAttackSeconds = instance.attackSeconds;
        auto selectedPlayer = player;
        auto rangePlayer = player;
        if (players) {
            float nearest = std::numeric_limits<float>::max();
            bool retained = false;
            for (const auto& p : *players) {
                const auto d = p.feet - glm::vec3(instance.restRoot[3]);
                if (glm::dot(d, d) < nearest) { nearest = glm::dot(d, d); rangePlayer = p; }
                const auto target = behavior.lunge.phase == ZombieLunge::Phase::ready || behavior.lunge.targetsDoor ?
                    behavior.targetPlayer : behavior.lunge.targetPlayer;
                if (p.id == target) { selectedPlayer = p; retained = true; }
            }
            if (!retained) {
                selectedPlayer = rangePlayer;
                if (behavior.sight != ZombieSight::none || behavior.awareness.previous != ZombieSight::none)
                    behavior.perception = {};
                behavior.awareness = {};
                behavior.attackClock = {};
                behavior.sight = ZombieSight::none;
                behavior.holdingAttackPosition = false;
                behavior.flanking.cancel();
                if (behavior.lunge.phase == ZombieLunge::Phase::windup && !behavior.lunge.targetsDoor)
                    cancelZombieLunge(behavior.lunge, now, &instance);
            }
        }
        if (distantIdle(behavior, instance, rangePlayer)) {
            if (!scenarioFallback) {
                stopZombieLocomotion(instance);
                if (wasWalking) markRenderChanged(id, false);
            }
            behaviors.remove(id);
            continue;
        }
        const auto beforeTransform = instance.transform;
        if (behavior.lunge.targetsWindow && instance.activeRagdoll && world.vehicles())
            checkWindowStrike(behavior, *world.vehicles());
        const auto beforeRoot = instance.restRoot;
        const auto beforeSeconds = instance.walkSeconds;
        const bool wasRunning = instance.running;
        const auto previousChase = instance.chaseRevision;
        const bool claimed = stepBehavior(behavior, instance, assets[instance.asset], selectedPlayer, world,
                     seconds, now, animationSeconds, staggerPerception_, behaviorStats_, crowd_, houseInvestigations_, behaviors, players,
                     scenarioFallback, attackHits_, attackNoises_);
        trackInvestigation(behavior, glm::vec3(instance.restRoot[3]), now, crowd_, behaviors);
        if (auto* trace = ZombieTrace::active) {
            if (behavior.state != previousState || behavior.perceptionSuspended != suspended)
                trace->record(behavior, ZombieTrace::Event::state);
            else if (trace->samplePositions && behavior.state != ZombieState::idle)
                trace->record(behavior, ZombieTrace::Event::position);
        }
        if (instance.chaseRevision != previousChase) {
            interiorBehaviors_.erase(id); // A discovered ambusher becomes an ordinary pursuer permanently.
            recordReaction(id, now, true);
        }
        if (behavior.state != ZombieState::houseInvestigating && behavior.state != ZombieState::chasing &&
            behavior.state != ZombieState::searching)
            houseInvestigations_.erase(id);
        if (zombie_profile::activeProfile)
            ++zombie_profile::activeProfile->behaviorStates[std::size_t(behavior.state)];
        if (claimed && scenarioDestination(id)) abandonScenarioRoute(id);
        publishMovement(id, beforeTransform != instance.transform, beforeRoot != instance.restRoot,
            wasWalking != instance.walking || wasRunning != instance.running || previousAttackClip != instance.attackClip,
            beforeSeconds != instance.walkSeconds || previousAttackSeconds != instance.attackSeconds);
        // Arrival or a completed looking turn can become idle in this step.
        // Keep the living zombie indexed for later activation and shooting.
        if (distantIdle(behavior, instance, rangePlayer)) {
            behaviors.remove(id);
            continue;
        }
    }
    phase.finish();
    updateScenarioRoutes(seconds, world, player, players);
    updateActiveAttacks(seconds);
}

} // namespace viewer
