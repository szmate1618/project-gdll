#include "blunt_damage.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>

namespace viewer {
namespace {
bool finite(glm::vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
}
BluntImpact bluntImpact(float inertiaKgM2, glm::vec3 swingAxis, glm::vec3 contactOffset,
                       glm::vec3 relativeVelocity, glm::vec3 normalIntoTarget) {
    if (!std::isfinite(inertiaKgM2) || inertiaKgM2 <= 0 || !finite(swingAxis) ||
        !finite(contactOffset) || !finite(relativeVelocity) || !finite(normalIntoTarget)) return {};
    const double axisLength = glm::length(glm::dvec3(swingAxis));
    const double normalLength = glm::length(glm::dvec3(normalIntoTarget));
    if (axisLength < 1e-9 || normalLength < 1e-9) return {};
    const auto axis = glm::dvec3(swingAxis) / axisLength;
    const auto normal = glm::dvec3(normalIntoTarget) / normalLength;
    const double closingSpeed = std::max(0.0, glm::dot(glm::dvec3(relativeVelocity), normal));
    if (closingSpeed <= 0) return {};
    const double lever = glm::dot(axis, glm::cross(glm::dvec3(contactOffset), normal));
    const double mass = 1 / (lever * lever / inertiaKgM2 + 1 / bluntTargetEffectiveMassKg);
    const double energy = .5 * mass * closingSpeed * closingSpeed;
    // Reference Broom Stick: full-speed square-on tip hit, held at the opposite
    // end (1.30 m lever), against the 10 kg effective target. The catalog swing
    // regression guards this energy anchor against geometry/calibration drift.
    constexpr double referenceBroomEnergyJoules = 16.14369;
    constexpr double referenceBroomDamage = .05;
    const double damage = referenceBroomDamage * energy / referenceBroomEnergyJoules;
    return {static_cast<float>(mass), static_cast<float>(energy), static_cast<float>(damage)};
}
} // namespace viewer
