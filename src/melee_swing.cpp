#include "melee_swing.hpp"
#include "sword_melee.hpp"
#include "crafted_swing.hpp"
#include "melee_thrust.hpp"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace viewer {
glm::vec3 MeleeSwingSample::velocityAt(glm::vec3 point) const {
    return gripVelocity + glm::cross(angularVelocity, point - glm::vec3(transform[3]));
}
MeleeSwingSample MeleeSwingSample::transformed(const glm::mat4& rigidFrame) const {
    return {rigidFrame * transform, glm::mat3(rigidFrame) * gripVelocity,
            glm::mat3(rigidFrame) * angularVelocity};
}
MeleeSwingSample sampleMeleeAttack(const SwordPose& pose, float playbackRate) {
    if (pose.attack == MeleeAttack::Swing) return sampleMeleeSwing(pose.direction, pose.elapsed, playbackRate);
    auto thrust = sampleMeleeThrust(pose.elapsed, playbackRate);
    if (pose.direction.y == 0) return thrust;
    // Ease into the latched heading during windup. Both the swept geometry
    // and the contact velocity must follow the displayed path.
    const float yaw = std::atan2(pose.direction.y, pose.direction.x) *
        glm::smoothstep(0.f, swordWindupSeconds, pose.elapsed);
    return thrust.transformed(glm::rotate(glm::mat4(1), yaw, glm::vec3(0,1,0)));
}
MeleeSwingSample sampleMeleeSwing(glm::vec2 direction, float elapsed, float playbackRate) {
    const float cut = std::clamp((elapsed - swordWindupSeconds) / swordCutSeconds, 0.f, 1.f);
    const float arc = glm::radians(swordCutArcDegrees);
    const float angle = arc * (.5f - cut);
    const glm::vec3 axis(-direction.y, direction.x, 0);
    // The upper body carries 135 degrees of the 180-degree cut; the wrists
    // supply the remaining 45. Hands stay in front of the torso at both ends.
    constexpr float armShare = .75f;
    constexpr float pi = 3.14159265358979323846f;
    // A nearly extended arm: only 4 cm of elbow extension through the centre.
    const float extension = std::sin(pi * cut);
    const float radius = .68f + .04f * extension * extension;
    const auto armRotation = glm::rotate(glm::mat4(1), armShare * angle, axis);
    const auto radial = glm::vec3(armRotation * glm::vec4(0, 0, -1, 0));
    // The virtual upper-body axis passes through the player's centreline at
    // raised-hand height. This retains the existing level cut's target height.
    const glm::vec3 grip = glm::vec3(0, -.06f, 0) + radial * radius;
    const auto rotation = glm::rotate(glm::mat4(1), angle, axis) *
        glm::rotate(glm::mat4(1), std::atan2(direction.y, direction.x), glm::vec3(0, 0, 1)) *
        glm::rotate(glm::mat4(1), glm::radians(-90.f), glm::vec3(1, 0, 0));
    MeleeSwingSample result;
    result.transform = glm::translate(glm::mat4(1), grip) * rotation;
    if (elapsed >= swordWindupSeconds && elapsed <= swordWindupSeconds + swordCutSeconds) {
        const float progressRate = playbackRate / swordCutSeconds;
        result.angularVelocity = axis * (-arc * progressRate);
        const float radialSpeed = .04f * pi * std::sin(2 * pi * cut) * progressRate;
        result.gripVelocity = glm::cross(armShare * result.angularVelocity, radial * radius) + radial * radialSpeed;
    }
    return result;
}
BluntImpact meleeSwingImpact(const MeleeSwingSample& motion, const CraftedSwingProperties& mass,
    glm::vec3 point, glm::vec3 relativeTranslation, glm::vec3 normalIntoTarget) {
    const float speedSquared = glm::dot(motion.angularVelocity, motion.angularVelocity);
    if (!(speedSquared > 1e-8f)) return {};
    const auto axis = motion.angularVelocity / std::sqrt(speedSquared);
    const auto grip = glm::vec3(motion.transform[3]);
    const auto centre = grip + glm::cross(motion.angularVelocity, motion.gripVelocity) / speedSquared;
    const auto offset = grip - centre;
    const auto massOffset = glm::mat3(motion.transform) * mass.centerOfMass;
    // General parallel-axis shift from a grip that need not be the centre of
    // mass. The motion is planar; offset is perpendicular to angular velocity.
    const float inertia = mass.inertiaKgM2 + mass.massKg *
        (glm::dot(offset, offset) + 2 * glm::dot(offset, massOffset));
    return bluntImpact(inertia, axis, point - centre,
        relativeTranslation + motion.velocityAt(point), normalIntoTarget);
}
} // namespace viewer
