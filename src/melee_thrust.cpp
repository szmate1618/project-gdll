#include "melee_thrust.hpp"
#include "player_attributes.hpp"
#include "sword_melee.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace viewer {
namespace {
constexpr float thrustExtensionMetres = .48f;
bool finite(glm::vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
float smooth(float value) { return value * value * (3 - 2 * value); }
}
MeleeSwingSample sampleMeleeThrust(float elapsed, float playbackRate) {
    if (!std::isfinite(elapsed)) elapsed = 0;
    const float progress = std::clamp((elapsed - swordWindupSeconds) / swordCutSeconds, 0.f, 1.f);
    const auto rotation = glm::rotate(glm::mat4(1), glm::radians(-90.f), glm::vec3(1, 0, 0));
    MeleeSwingSample result;
    result.transform = glm::translate(glm::mat4(1),
        glm::vec3(0, -.06f, -.28f - thrustExtensionMetres * smooth(progress))) * rotation;
    if (elapsed < swordWindupSeconds) {
        const float windup = smooth(std::clamp(elapsed / swordWindupSeconds, 0.f, 1.f));
        const auto rest = swordRestPose();
        auto drawn = glm::mat4_cast(glm::slerp(glm::quat_cast(rest), glm::quat_cast(rotation), windup));
        drawn[3] = glm::mix(rest[3], result.transform[3], windup);
        result.transform = drawn;
    } else if (elapsed <= swordWindupSeconds + swordCutSeconds &&
               std::isfinite(playbackRate) && playbackRate > 0) {
        result.gripVelocity.z = -thrustExtensionMetres * 6 * progress * (1 - progress) * playbackRate / swordCutSeconds;
    }
    return result;
}
float meleeThrustPlaybackRate(float massKg, float upperBodyMuscleMass) {
    if (!std::isfinite(massKg) || massKg <= 0) return 1;
    if (!std::isfinite(upperBodyMuscleMass)) upperBodyMuscleMass = 1;
    const double strength = std::clamp(upperBodyMuscleMass,
        PlayerAttributes::minimumMuscleMass, PlayerAttributes::maximumMuscleMass);
    constexpr double effectiveArmMassKg = 3;
    constexpr double referenceWeaponMassKg = 1.25;
    constexpr double referencePeakSpeed = 4;
    const double peakSpeed = referencePeakSpeed *
        std::sqrt(strength * (effectiveArmMassKg + referenceWeaponMassKg) / (effectiveArmMassKg + massKg));
    const double canonicalPeakSpeed = 1.5 * thrustExtensionMetres / swordCutSeconds;
    return static_cast<float>(peakSpeed / canonicalPeakSpeed);
}
BluntImpact meleeThrustImpact(const MeleeSwingSample& motion, float massKg,
        glm::vec3 relativeTranslation, glm::vec3 normalIntoTarget) {
    if (!std::isfinite(massKg) || massKg <= 0 || !finite(motion.gripVelocity) ||
        !finite(relativeTranslation) || !finite(normalIntoTarget)) return {};
    const double normalLength = glm::length(glm::dvec3(normalIntoTarget));
    if (normalLength < 1e-9) return {};
    const auto velocity = glm::dvec3(relativeTranslation) + glm::dvec3(motion.gripVelocity);
    const double closingSpeed = std::max(0.0, glm::dot(velocity, glm::dvec3(normalIntoTarget) / normalLength));
    if (closingSpeed <= 0) return {};
    const double mass = 1 / (1 / double(massKg) + 1 / bluntTargetEffectiveMassKg);
    const double energy = .5 * mass * closingSpeed * closingSpeed;
    return {static_cast<float>(mass), static_cast<float>(energy), bluntDamageFromEnergy(energy),
            glm::vec3(glm::dvec3(normalIntoTarget) * (mass * closingSpeed / normalLength))};
}
} // namespace viewer
