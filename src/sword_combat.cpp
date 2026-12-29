#include "sword_combat.hpp"
#include "melee_grip.hpp"
#include "collision_world.hpp"
#include "zombie_layer.hpp"
#include "dog_layer.hpp"
#include "dog_hit_query.hpp"
#include "crafted_swing.hpp"
#include "melee_swing.hpp"
#include "melee_windows.hpp"
#include "zombie_melee_query.hpp"
#include "inventory/item.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
void SwordCombat::update(SwordMelee& sword, const Camera& camera, double seconds,
        double animationSeconds, const CollisionWorld& world, ZombieLayer* zombies, DogLayer* dogs,
        const Item* item, glm::vec3 playerVelocity) {
    if (sword.pose(sword.startedAt()).attack == MeleeAttack::Thrust) {
        if (item) thrust_.update(sword, *item, modelYMeleeGrip(), camera, seconds,
            animationSeconds, world, zombies, dogs, playerVelocity, CraftedCombat::Response::NativeThrust);
        return;
    }
    if (!std::isfinite(sword.startedAt())) { startedAt_ = sword.startedAt(); return; }
    if (startedAt_ != sword.startedAt()) {
        startedAt_ = sword.startedAt(); sampled_ = swordWindupSeconds;
        hitZombies_.clear(); hitDogs_.clear();
        severedZombies_.clear(); createdCorpses_.clear();
        initialOverlaps_ = {};
    }
    const float end = std::clamp(static_cast<float>(sword.elapsed(seconds)),
        swordWindupSeconds, swordWindupSeconds + swordCutSeconds);
    if (end <= sampled_) return;
    std::vector<std::size_t> candidates;
    if (zombies) zombies->queryLivingNear(camera.position(), 2.5f, candidates);
    if (zombies) for (const auto& [id, handle] : createdCorpses_)
        if (id < zombies->instances.size() && zombies->instances[id].ragdoll && zombies->instances[id].ragdollHandle == handle)
            candidates.push_back(id);
    DogMeleeQuery dogContacts(dogs, camera.position(), 2.5f, animationSeconds);
    const auto eyeToWorld = glm::inverse(camera.view());
    const auto frame = [&](float elapsed) {
        auto pose = sword.pose(startedAt_); pose.elapsed = elapsed;
        return eyeToWorld * swordTransform(pose);
    };
    const auto explicitDamage = item ? item->inventory().meleeDamage : std::optional<float>(.2f);
    const auto properties = item && !item->inventory().model.parts.empty() ?
        craftedSwingProperties(item->inventory().model, modelYMeleeGrip()) : CraftedSwingProperties{};
    const auto impactAt = [&](glm::vec3 point, glm::vec3 targetVelocity, const MeleeSwingSample& motion) {
        // Blade rays supply a contact point but no surface normal. Treat the
        // cut as square-on, retaining its tangential normal under translation.
        return meleeSwingImpact(motion, properties, point, playerVelocity - targetVelocity, motion.velocityAt(point));
    };
    const auto segment = [&](glm::vec3 a, glm::vec3 b, const MeleeSwingSample& motion) {
        const float length = glm::distance(a, b);
        if (length < 1e-6f) return;
        const auto direction = (b - a) / length;
        const auto clear = [&](glm::vec3 point) {
            return world.lineOfSight(a, point) && world.lineOfSight(camera.position(), point);
        };
        for (const auto id : candidates) {
            const auto& instance = zombies->instances[id];
            if (instance.removed || severedZombies_.count(id) || initialOverlaps_.ignoresZombie(id)) continue;
            const auto corpse = createdCorpses_.find(id);
            if (instance.ragdoll && (corpse == createdCorpses_.end() || corpse->second != instance.ragdollHandle)) continue;
            const auto joint = zombies->traceMeleeJoint(id, a, b, animationSeconds);
            const auto body = hitZombies_.count(id) ? std::nullopt : zombies->traceMeleeBody(id, a, b, animationSeconds);
            const auto sever = [&] {
                if (!joint || (explicitDamage && *explicitDamage == 0)) return false;
                const auto point = a + direction * joint->distance;
                if (!clear(point) || !zombies->severJoint(id, joint->joint, point, direction, animationSeconds, world)) return false;
                severedZombies_.insert(id);
                if (!hitZombies_.count(id)) ++hitEvents_;
                return true;
            };
            const bool jointFirst = joint && (!body || joint->distance <= body->distance);
            if (jointFirst && sever()) continue;
            if (body) {
                const auto point = a + direction * body->distance;
                if (clear(point)) {
                    const auto impact = impactAt(point, instance.locomotionVelocity, motion);
                    const float damage = explicitDamage.value_or(impact.damage);
                    const auto velocity = playerVelocity + motion.velocityAt(point);
                    const auto incoming = glm::length(velocity) > 1e-6f ? glm::normalize(velocity) : direction;
                    // Configured sword hits retain their wound effects and
                    // original reaction direction for later corpse contacts.
                    const bool applied = damage == 0 || (explicitDamage ?
                        zombies->applyReportedShot(body->claim, a, direction, animationSeconds, world, ShotCaliber::high, 0, damage) :
                        zombies->applyBluntHit(body->claim, point, incoming, damage, animationSeconds, world));
                    if (applied) {
                        if (damage > 0) zombies->applyImpact(id, {impact.impulse, point}, animationSeconds);
                        ++hitEvents_;
                        hitZombies_.insert(id);
                        if (instance.ragdoll) createdCorpses_.emplace(id, instance.ragdollHandle);
                    }
                }
            }
            if (!jointFirst) sever();
        }
        if (dogs) {
            const auto hit = dogContacts.trace(a, b, world);
            if (hit && hit->distance <= length && !hitDogs_.count(hit->dog) &&
                world.lineOfSight(camera.position(), a + direction * hit->distance)) {
                const auto point = a + direction * hit->distance;
                const auto impact = impactAt(point, dogs->instances[hit->dog].locomotionVelocity, motion);
                dogs->damage(hit->dog, explicitDamage.value_or(impact.damage));
                hitDogs_.insert(hit->dog);
            }
        }
    };
    auto previous = frame(sampled_);
    const MeleeWindows glass(world,camera.position());
    const std::array<glm::vec3, 2> blade{{{0, swordBladeBase, 0}, {0, swordBladeTip, 0}}};
    if (!initialOverlaps_.captured()) {
        ZombieMeleeQuery zombieContacts(zombies, candidates, animationSeconds);
        initialOverlaps_.capture({meleeSweep(blade.data(), blade.size(), previous, previous)}, zombieContacts, dogContacts);
    }
    initialOverlaps_.excludeDogs(dogContacts);
    // Fixed animation-time steps, independent of frame rate or input cadence.
    while (sampled_ < end) {
        const float next = std::min(end, sampled_ + 1.f / 180);
        const auto current = frame(next);
        const auto motion = sampleMeleeSwing(sword.pose(startedAt_).direction, next, sword.playbackRate()).transformed(eyeToWorld);
        if (!glass.empty()) glass.strike(meleeSweep(blade.data(),blade.size(),previous,current),motion,
                                         playerVelocity,item?item->inventory().model.massKg:1.25f,seconds);
        segment(glm::vec3(current * glm::vec4(0, swordBladeBase, 0, 1)),
                glm::vec3(current * glm::vec4(0, swordBladeTip, 0, 1)), motion);
        // Connect previous and current blade positions to catch thin limbs.
        for (int i = 0; i <= 10; ++i) {
            const glm::vec4 point(0, glm::mix(swordBladeBase, swordBladeTip, i / 10.f), 0, 1);
            segment(glm::vec3(previous * point), glm::vec3(current * point), motion);
        }
        previous = current; sampled_ = next;
    }
}
}
