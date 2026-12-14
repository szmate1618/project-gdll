#pragma once

#include "acoustics.hpp"
#include "melee_combat.hpp"
#include "player_body.hpp"
#include "player_hit_location.hpp"
#include "player_vitals.hpp"

#include <cmath>
#include <vector>

namespace viewer {
// Shared by CameraRig (standalone) and FPSController (server). The weapon
// trigger checks cooldown first. Charge only when a physical hand accepts.
template<class Movement>
bool startPlayerPunch(Movement& movement, PlayerBody& body, MeleeCombat& combat,
                      glm::vec3 direction, const CollisionWorld& scene, PunchStyle style,
                      const PlayerHealth& health) {
    const float cost = punchCost(style);
    if (movement.exertion().stamina < cost ||
        !combat.punch(body, body.eyePosition(), direction, scene, style, playerInjuryArms(health))) return false;
    movement.spendCombatStamina(cost);
    return true;
}

inline constexpr float guardedDamageFraction = .30f;
enum class PlayerHitResult { ignored, hit, blocked };

// Until the contact is known, either affordable arm can justify raising guard.
inline void setPlayerGuard(PlayerBody& body, bool held, float stamina, const PlayerHealth& health) {
    body.setGuard(held, !held || playerInjuryArms(health).canGuard(stamina));
}

// Resolve against the same start-of-step pose used for targeting. Read the
// raised arms before block() applies recoil. Only an accepted guard redirects.
template<class Movement, class Hit>
PlayerHitResult receivePlayerHit(PlayerVitals& vitals, Movement& movement, PlayerBody* body,
                                 const PlayerHitPose& player, const Hit& hit) {
    if (!(hit.damage > 0) || !std::isfinite(hit.damage) || vitals.health() <= 0) return PlayerHitResult::ignored;
    const auto pose = body ? body->pose() : PlayerBodyPose{};
    // Resolve affordability before this wound changes the next block's
    // cost. Only a frontal hit on a raised guard can knock the arms aside.
    if (body && pose.guard > 0) {
        const auto forearm = guardingForearm(pose, hit.contact);
        const auto arms = playerInjuryArms(vitals.healthState());
        const float cost = arms.arm(forearm == InjuryBodyPart::RightForearm).blockStamina();
        if (body->block(hit.direction, movement.exertion().stamina >= cost)) {
            if (vitals.applyDamage(hit.damage * guardedDamageFraction, forearm) <= 0) return PlayerHitResult::ignored;
            movement.spendCombatStamina(cost);
            return PlayerHitResult::blocked;
        }
    }
    const auto part = playerHitLocation(player, hit.contact, pose);
    return vitals.applyDamage(hit.damage, part) > 0 ? PlayerHitResult::hit : PlayerHitResult::ignored;
}

// Bird passes occur after movement and are not guardable. Keep every contact
// separate so two birds can create wounds on different body parts in one tick.
inline bool receiveBirdHits(PlayerVitals& vitals, const FPSController& player, const PlayerBody& body,
                            const std::vector<glm::vec3>& contacts) {
    if (contacts.empty()) return false;
    const auto before = vitals.damageEvents();
    const auto target = playerHitPose(player);
    const auto pose = body.pose();
    for (const auto point : contacts) {
        if (vitals.applyDamage(.01f, playerHitLocation(target, point, pose)) <= 0) break;
    }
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
