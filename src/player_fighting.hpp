#pragma once

#include "acoustics.hpp"
#include "melee_combat.hpp"
#include "player_body.hpp"

namespace viewer {
// Shared by CameraRig (standalone) and FPSController (server). The weapon
// trigger checks cooldown first. Charge only when a physical hand accepts.
template<class Movement>
bool startPlayerPunch(Movement& movement, PlayerBody& body, MeleeCombat& combat,
                      glm::vec3 direction, const CollisionWorld& scene, PunchStyle style) {
    const float cost = punchCost(style);
    if (movement.exertion().stamina < cost ||
        !combat.punch(body, body.eyePosition(), direction, scene, style)) return false;
    movement.spendCombatStamina(cost);
    return true;
}

template<class Movement>
bool guardPlayerHit(Movement& movement, PlayerBody& body, glm::vec3 incoming, float damage) {
    if (!(damage > 0) || movement.exertion().stamina < blockCost || !body.block(incoming)) return false;
    movement.spendCombatStamina(blockCost);
    return true;
}
inline constexpr float guardedDamageFraction = .30f;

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
