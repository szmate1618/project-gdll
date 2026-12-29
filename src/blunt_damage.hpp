#pragma once

#include <glm/vec3.hpp>

namespace viewer {
// Effective contact response, not the target's total body mass. Swing calibration
// shares this value to retain the reference axe's energy optimum. Units: kg.
inline constexpr double bluntTargetEffectiveMassKg = 10;

struct BluntImpact {
    float effectiveMassKg = 0;
    float energyJoules = 0;
    float damage = 0; // Base health loss: 1 is full health; uncapped, before body-region modifiers.
    glm::vec3 impulse{0}; // Normal impulse into the target in N s, independent of damage overrides.
};

// Shared collision-energy calibration for rotating and translating melee.
// Positive joules map linearly to normalized health damage, without a cap.
float bluntDamageFromEnergy(double energyJoules);

// Rotational impact about the supplied axis against the effective target mass
// above. contactOffset is measured from that axis's origin. All vectors share
// a world-space metre frame; relativeVelocity is weapon minus
// target m/s, and normalIntoTarget points from the weapon into the target.
// The target mass and energy-to-health mapping are gameplay tuning.
// Positive collision energy scales linearly from a 5% reference broom hit.
BluntImpact bluntImpact(float inertiaKgM2, glm::vec3 swingAxis, glm::vec3 contactOffset,
                       glm::vec3 relativeVelocity, glm::vec3 normalIntoTarget);
} // namespace viewer
