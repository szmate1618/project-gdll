#pragma once

#include "acoustics.hpp"
#include "boid/bird_contact.hpp"
#include "fps_controller.hpp"
#include "melee_combat.hpp"
#include "melee_strain.hpp"
#include "player_attributes.hpp"
#include "player_body.hpp"
#include "player_hit_location.hpp"
#include "player_vitals.hpp"
#include "zombie_attack.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace viewer {
// Shared by CameraRig (standalone) and FPSController (server). The weapon
// trigger checks cooldown first. Charge only when a physical hand accepts.
template<class Movement>
bool startPlayerPunch(Movement& movement, PlayerBody& body, MeleeCombat& combat,
                      glm::vec3 direction, const CollisionWorld& scene, PunchStyle style,
                      PlayerHealth& health, std::uint32_t seed = 0) {
    const MeleeStrain fatigue(movement.exertion(),seed);
    const float speed = muscleSpeedMultiplier(health.attributes().upperBodyMuscleMass());
    if (!combat.punch(body, body.eyePosition(), fatigue.aim(direction), scene, style,
                      playerInjuryArms(health), speed * fatigue.speed)) return false;
    movement.spendCombatStamina(punchCost(style));
    if (MeleeStrain::sample(seed+3) < fatigue.wristRisk) {
        // An accepted strike selects the opposite hand for the next punch.
        const auto wrist = body.pose().nextRight ? InjuryBodyPart::LeftWrist : InjuryBodyPart::RightWrist;
        const auto& wounds = health.injuries();
        if (std::none_of(wounds.begin(),wounds.end(),[&](const auto& wound) {
                return wound.bodyPart() == wrist && wound.type() == InjuryType::Bruise;
            }))
            health.addInjury({wrist, InjuryType::Bruise, .003f, .009f});
    }
    return true;
}

inline constexpr float guardedDamageFraction = .30f;
enum class PlayerHitResult { ignored, hit, blocked };

// Until the contact is known, either affordable arm can justify raising guard.
inline void setPlayerGuard(PlayerBody& body, bool held, float stamina, const PlayerHealth& health) {
    body.setGuard(held, !held || playerInjuryArms(health).canGuard(stamina));
}

struct DogAttackHit;
inline InjuryCause attackCause(const DogAttackHit&, const PlayerHitPose&) {
    return InjuryCause::DogBite;
}

inline InjuryCause attackCause(const ZombieAttackHit& hit, const PlayerHitPose& player) {
    // Weak relative-speed lunges and sweeps across the edge of the body scrape.
    // Use the horizontal approach angle so high and low hits follow the same rule.
    const auto offset = player.feet - hit.contact;
    const glm::vec2 inward(offset.x, offset.z), travel(hit.direction.x, hit.direction.z);
    const float lengths = glm::dot(inward, inward) * glm::dot(travel, travel);
    const float alignment = glm::dot(inward, travel);
    const bool glancing = lengths > 1e-12f && alignment * alignment < .25f * lengths;
    return glancing || hit.damage < .75f * zombieBaseAttackDamage ?
        InjuryCause::ZombieGraze : InjuryCause::ZombieStrike;
}

// Resolve against the same start-of-step pose used for targeting. Read the
// raised arms before block() applies recoil. Only an accepted guard redirects.
template<class Movement, class Hit>
PlayerHitResult receivePlayerHit(PlayerVitals& vitals, Movement& movement, PlayerBody* body,
                                 const PlayerHitPose& player, const Hit& hit) {
    if (!(hit.damage > 0) || !std::isfinite(hit.damage) || vitals.health() <= 0) return PlayerHitResult::ignored;
    const auto cause = attackCause(hit, player);
    const float damage = cause == InjuryCause::ZombieGraze ?
        std::min(hit.damage, .5f * zombieBaseAttackDamage) : hit.damage;
    const auto pose = body ? body->pose() : PlayerBodyPose{};
    // Resolve affordability before this wound changes the next block's
    // cost. Only a frontal hit on a raised guard can knock the arms aside.
    if (body && pose.guard > 0) {
        const auto forearm = guardingForearm(pose, hit.contact);
        const auto arms = playerInjuryArms(vitals.healthState());
        const float cost = arms.arm(forearm == InjuryBodyPart::RightForearm).blockStamina();
        if (body->block(hit.direction, movement.exertion().stamina >= cost)) {
            if (vitals.applyDamage(damage * guardedDamageFraction, forearm, InjuryCause::Block) <= 0)
                return PlayerHitResult::ignored;
            movement.spendCombatStamina(cost);
            return PlayerHitResult::blocked;
        }
    }
    const auto part = playerHitLocation(player, hit.contact, pose);
    return vitals.applyDamage(damage, part, cause) > 0 ? PlayerHitResult::hit : PlayerHitResult::ignored;
}

// Landing damage is a fraction of this player's base pool. The movement
// controller reports a touchdown once, even across multiple physics substeps.
inline bool receivePlayerLanding(PlayerVitals& vitals, PlayerLanding landing) {
    constexpr float sprainSpeed = 7.f, fractureSpeed = 10.f;
    if (!std::isfinite(landing.speed) || landing.speed < sprainSpeed) return false;
    const bool fracture = landing.speed >= fractureSpeed;
    const auto part = fracture ?
        (landing.left ? InjuryBodyPart::LeftLowerLeg : InjuryBodyPart::RightLowerLeg) :
        (landing.left ? InjuryBodyPart::LeftAnkle : InjuryBodyPart::RightAnkle);
    const float fraction = fracture ? std::min(.5f, .18f + .02f * (landing.speed - fractureSpeed)) :
        .06f + .015f * (landing.speed - sprainSpeed);
    return vitals.applyDamage(fraction * vitals.attributes().baseStats().health, part,
        fracture ? InjuryCause::SevereFall : InjuryCause::HardLanding) > 0;
}

// The first hit locates a pass's abrasion. Later hits add damage immediately.
inline bool receiveBirdHits(PlayerVitals& vitals, const FPSController& player, const PlayerBody& body,
                            const BirdContacts& contacts) {
    if (contacts.empty()) return false;
    const auto before = vitals.damageEvents();
    const auto target = playerHitPose(player);
    const auto pose = body.pose();
    for (const auto& hit : contacts)
        vitals.birdContact(hit.pass, playerHitLocation(target, hit.point, pose));
    return vitals.damageEvents() != before;
}

// Existing positional material sounds, without a second physics impulse or
// a second AI noise event. A miss gets a separate air sweep.
inline ImpactSound punchImpact(const PlayerBody& body) {
    const auto at = body.outcomePosition();
    if (body.outcome() == PunchOutcome::obstacle)
        return {at, AcousticMaterial::rock, true, .86f, .14f, .85f, .54f};
    if (body.outcome() == PunchOutcome::block)
        return {at, AcousticMaterial::soft, true, .57f, 0, .74f, .58f};
    return {at, AcousticMaterial::soft, false, .29f, .14f, 1.36f, .86f};
}
} // namespace viewer
