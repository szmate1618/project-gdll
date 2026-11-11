#pragma once

#include <glm/vec3.hpp>

namespace viewer {
// Shared with swing calibration: changing the effective target also moves the
// inertia that maximizes collision energy. This is gameplay tuning, in kg.
inline constexpr double bluntTargetEffectiveMassKg = 1;

struct BluntImpact {
    float effectiveMassKg = 0;
    float energyJoules = 0;
    float damage = 0; // Normalized base health loss, before body-region modifiers.
};

// Fixed-grip rotational impact against a 1 kg effective target region. All
// vectors share a world-space metre frame; relativeVelocity is weapon minus
// target m/s, and normalIntoTarget points from the weapon into the target.
// The target mass and energy-to-health mapping are gameplay tuning.
BluntImpact bluntImpact(float inertiaKgM2, glm::vec3 swingAxis, glm::vec3 contactOffset,
                       glm::vec3 relativeVelocity, glm::vec3 normalIntoTarget);
} // namespace viewer
