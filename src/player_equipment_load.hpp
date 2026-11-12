#pragma once

#include <algorithm>

namespace viewer {

// Fractions of attribute-adjusted base movement stats. Lower-body muscle mass
// scales the penalty linearly on either side of 1, through (0.5, 2) and (2, 0.5).
struct PlayerEquipmentPenalties {
    float movement;
    float jumpHeight;
};

inline PlayerEquipmentPenalties playerEquipmentPenalties(float kilograms, float lowerBodyMuscleMass) {
    const float strengthScale = lowerBodyMuscleMass < 1 ?
        3 - 2 * lowerBodyMuscleMass : 1.5f - .5f * lowerBodyMuscleMass;
    const float weightedMass = kilograms * strengthScale;
    return {std::clamp(.005f * weightedMass, 0.f, 1.f),
            std::clamp(.0025f * weightedMass, 0.f, 1.f)};
}

} // namespace viewer
