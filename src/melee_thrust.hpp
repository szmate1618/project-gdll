#pragma once

#include "melee_swing.hpp"

namespace viewer {
// Aimed, forward translation of the saved palm. Uses the same canonical
// windup/strike/recovery clock as a directional cut, with a separate rate.
// Active-strike velocities use real seconds; windup has no damaging motion.
MeleeSwingSample sampleMeleeThrust(float elapsed, float playbackRate = 1);

// Gameplay work budget: a 3 kg effective arm and 1.25 kg reference weapon
// reach 4 m/s peak speed at default strength. The player's upper-body muscle
// mass scales work; weapon mass reduces speed without an artificial floor.
float meleeThrustPlaybackRate(float massKg, float upperBodyMuscleMass = 1);

// Pure translation uses finite weapon mass rather than a rotational lever.
// Relative translation is player minus target velocity, in the sample's frame.
BluntImpact meleeThrustImpact(const MeleeSwingSample& motion, float massKg,
    glm::vec3 relativeTranslation, glm::vec3 normalIntoTarget);
} // namespace viewer
