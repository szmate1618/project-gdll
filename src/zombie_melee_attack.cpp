#include "zombie_melee_attack.hpp"
#include "zombie_layer.hpp"
#include "zombie_chase.hpp"
#include "zombie_hit_capsules.hpp"
#include "zombie_animation.hpp"
#include "vehicle_layer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {
namespace {
int handBone(const AnimatedModel& asset, bool right) {
    const char* name = right ? "bip R Hand" : "bip L Hand";
    for (std::size_t i = 0; i < asset.skeleton.size(); ++i)
        if (asset.skeleton[i].name == name) return static_cast<int>(i);
    return -1;
}

glm::vec3 handPosition(const AnimatedModel& asset, const ZombieInstance& instance,
                       const BakedAnimationClip& clip, int bone, double seconds) {
    const float frame = clampedAnimationFrame(clip.duration, clip.frameCount, seconds);
    const auto first = static_cast<std::size_t>(frame);
    const auto second = std::min(first + 1, clip.frameCount - 1);
    const auto count = asset.skeleton.size();
    // Baked bone translations use the exact vertex-animation sampling times.
    // Only this hand is sampled; attacks never evaluate the whole crowd rig.
    const auto point = glm::mix(clip.boneFrames.at(first * count + std::size_t(bone))[3],
        clip.boneFrames.at(second * count + std::size_t(bone))[3], frame - std::floor(frame));
    return glm::vec3(instance.transform * point);
}

bool blocked(const CollisionWorld& world, glm::vec3 start, glm::vec3 end, bool window) {
    if (!world.lineOfSight(start, end)) return true;
    // As with seated lean, keep scene contacts but omit the solid walking
    // hull. Physical arm contacts and live panel checks handle the car.
    return !world.contacts(end - glm::vec3(0, zombieHandRadius, 0),
        zombieHandRadius, 2 * zombieHandRadius, 0, 0, window ? ContactPolicy::seatedLean : ContactPolicy::complete).empty();
}

bool vehicleCover(const VehicleLayer& cars, glm::vec3 chest, glm::vec3 wrist, const ZombiePlayer& victim) {
    if (cars.blocksSight(chest,wrist) || cars.panelHit(chest,wrist-chest,glm::distance(chest,wrist))) return true;
    if (!victim.cabinCar) return false;
    // The wrist and player capsules can touch on opposite sides of a
    // thin pane. Check the last few centimetres to the seated body too.
    const glm::vec3 body(victim.feet.x,wrist.y,victim.feet.z);
    return cars.panelHit(wrist,body-wrist,glm::distance(wrist,body)).has_value();
}

float contact(glm::vec3 start, glm::vec3 end, const ZombiePlayer& player) {
    if (player.collisionBox) {
        const auto overlaps = [&](float fraction) {
            return collisionBoxCapsuleContact(*player.collisionBox, start,
                glm::mix(start, end, fraction), zombieHandRadius).has_value();
        };
        if (!overlaps(1)) return std::numeric_limits<float>::infinity();
        if (overlaps(0)) return 0;
        // Preserve first-contact ordering between players. Each tested segment
        // includes the hand's start, so overlap is monotonic as it grows.
        float low = 0, high = 1;
        for (int i = 0; i < 16; ++i) {
            const float middle = (low + high) * .5f;
            if (overlaps(middle)) high = middle;
            else low = middle;
        }
        return high;
    }
    ZombieBoneCapsule capsule;
    capsule.bone = 0;
    const float radius = std::min(player.radius, player.height * .5f);
    capsule.a = {0, radius, 0}; capsule.b = {0, player.height - radius, 0};
    capsule.radius = radius + zombieHandRadius;
    static const std::vector<glm::mat4> identity{glm::mat4(1)};
    const auto movement = end - start;
    const auto direction = glm::dot(movement, movement) > 1e-12f ? movement : glm::vec3(0, 1e-6f, 0);
    float fraction = 0;
    return zombieCapsuleRay(start - player.feet, direction, glm::mat4(1), capsule, identity, fraction) &&
        fraction <= 1 ? fraction : std::numeric_limits<float>::infinity();
}
}

bool hasZombieMeleeAttack(const AnimatedModel& asset) {
    return asset.attackLeftClip && asset.attackRightClip && handBone(asset, false) >= 0 && handBone(asset, true) >= 0;
}

float zombieDoorReach(const AnimatedModel& asset, const ZombieInstance& instance) {
    // Leave room for the running hands and the forward step in the swing.
    // Shorter custom clips must still be able to touch the panel.
    float reach = maximumZombieDoorReach;
    for (bool right : {false, true}) {
        const auto& clip = right ? asset.attackRightClip : asset.attackLeftClip;
        const int hand = handBone(asset, right);
        if (!clip || hand < 0) return 0;
        float forward = 0;
        for (std::size_t i = hand; i < clip->boneFrames.size(); i += asset.skeleton.size())
            forward = std::max(forward, (instance.chaseNormalization * clip->boneFrames[i][3]).z);
        reach = std::min(reach, forward + zombieHandRadius);
    }
    return reach;
}

namespace {
bool beginMeleeAttack(ZombieLunge& cycle, ZombieInstance& instance,
                      const AnimatedModel& asset, glm::vec3 target, double now) {
    if (cycle.phase != ZombieLunge::Phase::ready || now < cycle.nextAttackSeconds || !hasZombieMeleeAttack(asset))
        return false;
    const auto offset = target - glm::vec3(instance.restRoot[3]);
    const auto direction = glm::vec2(offset.x, offset.z);
    if (glm::length(direction) < 1e-5f) return false;
    instance.activationPose = sampleZombiePose(asset, instance, now);
    turnZombieToward(instance, glm::normalize(direction), 2.f);
    instance.attackClip = cycle.nextRight ? 2 : 1;
    instance.attackSeconds = 0;
    instance.running = false;
    const auto& clip = cycle.nextRight ? *asset.attackRightClip : *asset.attackLeftClip;
    cycle.nextRight = !cycle.nextRight;
    cycle.animated = true;
    cycle.phase = ZombieLunge::Phase::windup;
    cycle.elapsed = 0;
    cycle.strikeStopped = false;
    cycle.swingPitch = 0; // Door strikes retain the authored height.
    cycle.physicalHandValid = false;
    cycle.targetPlayer = 0;
    cycle.targetsDoor = false;
    cycle.nextAttackSeconds = now + clip.duration + zombieAttackCooldownSeconds;
    return true;
}
} // namespace

bool beginZombieMeleeAttack(ZombieLunge& cycle, ZombieInstance& instance,
                           const AnimatedModel& asset, const ZombiePlayer& player, double now, const glm::vec3* window) {
    if (!beginMeleeAttack(cycle, instance, asset, window ? *window : player.feet, now)) return false;
    cycle.targetPlayer = player.id;
    cycle.targetsWindow = window != nullptr;
    // The clips already reach a standing player's upper body on level ground.
    // Commit to the change in chest height now so a later duck can dodge it.
    const auto offset = (window ? *window : player.feet) - glm::vec3(instance.restRoot[3]);
    // At arm's length the rising part of the swipe reaches the window
    // earlier (and higher) than the normal contact with a player's chest.
    const float drop = window ? 1.50f - offset.y : .75f * (1.8f - player.height) - offset.y;
    if (std::abs(drop) > .03f) {
        const float reach = std::max(.85f, glm::length(glm::vec2(offset.x, offset.z)));
        cycle.swingPitch = std::clamp(std::atan2(drop, reach), glm::radians(-20.f), glm::radians(40.f));
    }
    return true;
}

bool beginZombieDoorAttack(ZombieLunge& cycle, ZombieInstance& instance,
                          const AnimatedModel& asset, glm::vec3 contact, double now) {
    if (!beginMeleeAttack(cycle, instance, asset, contact, now)) return false;
    cycle.targetsDoor = true;
    return true;
}

void stepZombieMeleeAttack(ZombieLunge& cycle, ZombieInstance& instance,
                          const AnimatedModel& asset, const CollisionWorld& world, std::size_t zombie,
                          const ZombiePlayer* players, std::size_t playerCount, float seconds, double now,
                          std::vector<ZombieAttackHit>& hits, std::size_t& hitRays, std::vector<NoiseEvent>* noises) {
    if (cycle.phase == ZombieLunge::Phase::ready) return;
    if (instance.removed || instance.ragdoll || !instance.attackClip) {
        cancelZombieLunge(cycle, now, &instance); return;
    }
    const bool right = instance.attackClip == 2;
    const auto& clip = right ? *asset.attackRightClip : *asset.attackLeftClip;
    const int bone = handBone(asset, right);
    const double before = instance.attackSeconds;
    const double after = std::min(before + seconds, double(clip.duration));
    // The pack winds up before ~0.6 s and swings fastest around 0.8--1.0 s.
    // Only that forward swing can injure; idle, windup and retraction cannot.
    const double strikeStart = clip.duration * .25, strikeEnd = clip.duration * .55;
    const bool physical = instance.activeRagdoll;
    glm::vec3 solvedHand{0};
    if (physical)
        solvedHand = glm::vec3(instance.transform * instance.ragdollBones.at(std::size_t(bone)) *
            glm::inverse(asset.skeleton.at(std::size_t(bone)).inverseBind)[3]);
    double time = std::max(physical ? before - seconds : before, strikeStart);
    const double end = std::min(physical ? before : after, strikeEnd);
    auto hand = physical ? (cycle.physicalHandValid ? cycle.previousHand : solvedHand) :
        handPosition(asset, instance, clip, bone, time);
    while (!cycle.strikeStopped && time < end) {
        const double next = physical ? end : std::min(end, time + 1.0 / 120);
        const auto desired = physical ? solvedHand : handPosition(asset, instance, clip, bone, next);
        const float speed = glm::length(desired - hand) / float(std::max(next - time, 1e-6));
        const auto emitContact = [&](glm::vec3 position) {
            if (noises && !physical) if (const auto noise = zombieImpactNoise(position, speed)) noises->push_back(*noise);
        };
        // Trace from the supported torso too: a hand already behind a newly
        // closed door must not injure someone through that door.
        const auto chest = glm::vec3(instance.restRoot[3]) + glm::vec3(0, cycle.targetsWindow ? 1.4f : 1.2f, 0);
        const bool handBlocked = blocked(world, hand, desired, cycle.targetsWindow);
        if (handBlocked || !world.lineOfSight(chest, desired)) {
            if (handBlocked) emitContact(desired);
            cycle.strikeStopped = true; break;
        }
        if (cycle.targetsWindow && !physical && world.vehicles()) {
            // The walking hull encloses even a broken window. Test the live
            // fitted panels for custom rigs that lack physical contacts.
            auto& cars = *world.vehicles();
            const auto ray = desired - chest;
            const auto panel = cars.panelHit(chest, ray, glm::length(ray) + zombieHandRadius);
            if (panel) {
                if (vehicleGlass(panel->part)) cars.strikePane(panel->car, panel->part);
                emitContact(panel->point);
                cycle.strikeStopped = true;
                break;
            }
        }
        float nearest = std::numeric_limits<float>::infinity();
        const ZombiePlayer* victim = nullptr;
        for (std::size_t p = 0; p < playerCount; ++p) {
            const float fraction = contact(hand, desired, players[p]);
            if (fraction < nearest || (fraction == nearest && victim && players[p].id < victim->id)) {
                nearest = fraction; victim = &players[p];
            }
        }
        if (victim) {
            const auto impact = glm::mix(hand, desired, nearest);
            emitContact(impact);
            const auto* cars = world.vehicles();
            const bool covered = cars && (cycle.targetsWindow || victim->cabinCar) &&
                                 vehicleCover(*cars,chest,impact,*victim);
            if (!covered && canZombieAttack(instance, *victim, world, hitRays, ZombieSightCone::swipeContact)) {
                const auto travel = desired - hand;
                hits.push_back({zombie, victim->id, zombieBaseAttackDamage,
                    glm::dot(travel, travel) > 1e-12f ? travel : victim->feet - glm::vec3(instance.restRoot[3]),
                    impact});
            }
            cycle.strikeStopped = true; // One physical contact consumes the swing.
        }
        hand = desired; time = next;
    }
    if (physical) { cycle.previousHand = solvedHand; cycle.physicalHandValid = true; }
    instance.attackSeconds = after;
    stopZombieLocomotion(instance);
    cycle.phase = after < strikeStart ? ZombieLunge::Phase::windup :
        after < strikeEnd ? ZombieLunge::Phase::striking : ZombieLunge::Phase::recovering;
    if (after >= clip.duration) cancelZombieLunge(cycle, now, &instance);
}
} // namespace viewer
