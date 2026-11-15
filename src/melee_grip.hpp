#pragma once

#include "inventory/item.hpp"
#include <glm/gtc/quaternion.hpp>

namespace viewer {
// A shaft crosses the saved hand along palm +X. Directional melee uses +Y
// along the weapon and +Z as its rotation axis. Keep the saved palm frame
// unchanged; convert it only when evaluating equipped geometry and mass.
inline glm::quat palmToMeleeRotation() {
    constexpr float halfSqrtTwo = .7071067811865476f;
    return {halfSqrtTwo, 0, 0, halfSqrtTwo}; // +90 degrees about +Z.
}
inline glm::quat modelToMeleeRotation(const ItemGrip& grip) {
    return glm::normalize(palmToMeleeRotation() * glm::conjugate(glm::normalize(grip.rotation)));
}
// Native sword/axe models already extend along model +Y. This palm pose
// preserves their existing melee frame, also for authored arena equipment.
inline ItemGrip modelYMeleeGrip(glm::vec3 position = {}) {
    return {position, palmToMeleeRotation()};
}
} // namespace viewer
