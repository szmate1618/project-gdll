#pragma once
#include "blunt_damage.hpp"
#include <glm/glm.hpp>

namespace viewer {
// Cutting lines reach this far into a target along the leading grip axis (+X).
inline constexpr float meleeBladeLead = .05f;
struct CraftedSwingProperties;
struct SwordPose;
// A rigid weapon frame and its instantaneous motion. Eye-local X right, Y up,
// forward -Z; positions are metres and velocities use real seconds. The saved
// palm is the weapon origin, but moves along an upper-body arm arc.
struct MeleeSwingSample {
    glm::mat4 transform{1};
    glm::vec3 gripVelocity{0};
    glm::vec3 angularVelocity{0};
    glm::vec3 velocityAt(glm::vec3 point) const;
    MeleeSwingSample transformed(const glm::mat4& rigidFrame) const;
};

// Canonical cut time, before contact clamping/recovery. Direction is normalized
// screen-space drag (X right, Y up). Playback rate scales both velocity terms.
MeleeSwingSample sampleMeleeSwing(glm::vec2 direction, float elapsed, float playbackRate = 1);
MeleeSwingSample sampleMeleeAttack(const SwordPose& pose, float playbackRate = 1);
// Shift grip-local mass properties to the instantaneous centre of the moving
// weapon before evaluating impact. This keeps the existing damage conversion.
BluntImpact meleeSwingImpact(const MeleeSwingSample& motion, const CraftedSwingProperties& mass,
    glm::vec3 point, glm::vec3 relativeTranslation, glm::vec3 normalIntoTarget);
} // namespace viewer
