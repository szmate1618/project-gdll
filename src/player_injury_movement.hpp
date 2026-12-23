#pragma once

#include "player_health.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {

// Injury-only multipliers. Movement selects the lower multiplier of these and
// stamina. Kept in movement checkpoints so replay does not need medical records.
struct PlayerInjuryMovement {
    float speed = 1;
    float forwardAcceleration = 1;
    float leftAcceleration = 1;
    float rightAcceleration = 1;
    float stroke = 1; // Arm contribution to swimming.
    float leftArm = 0, rightArm = 0; // Worst impairment of each supporting arm.

    // Pushing to the left loads the right leg and vice versa.
    float legPenalty(bool right) const { return 2 * (1 - (right ? leftAcceleration : rightAcceleration)); }

    bool valid() const {
        const auto within = [](float value, float minimum) {
            return std::isfinite(value) && value >= minimum && value <= 1;
        };
        return within(speed, .75f) && within(forwardAcceleration, .5f) &&
            within(leftAcceleration, .5f) && within(rightAcceleration, .5f) && within(stroke, .5f) &&
            within(leftArm, 0) && within(rightArm, 0);
    }
};

inline PlayerInjuryMovement playerInjuryMovement(const PlayerHealth& health) {
    const float tolerance = health.attributes().baseStats().painTolerance;
    float leftPenalty = 0, rightPenalty = 0, leftArm = 0, rightArm = 0;
    for (const auto& injury : health.injuries()) {
        switch (injury.bodyPart()) {
        case InjuryBodyPart::LeftHand: case InjuryBodyPart::LeftWrist:
        case InjuryBodyPart::LeftForearm: case InjuryBodyPart::LeftElbow:
        case InjuryBodyPart::LeftUpperArm: case InjuryBodyPart::LeftShoulder:
            leftArm = std::max(leftArm, injury.limbPenalty(tolerance));
            break;
        case InjuryBodyPart::RightHand: case InjuryBodyPart::RightWrist:
        case InjuryBodyPart::RightForearm: case InjuryBodyPart::RightElbow:
        case InjuryBodyPart::RightUpperArm: case InjuryBodyPart::RightShoulder:
            rightArm = std::max(rightArm, injury.limbPenalty(tolerance));
            break;
        case InjuryBodyPart::LeftFoot:
        case InjuryBodyPart::LeftLowerLeg:
        case InjuryBodyPart::LeftUpperLeg:
        case InjuryBodyPart::LeftAnkle:
        case InjuryBodyPart::LeftKnee:
        case InjuryBodyPart::LeftHip:
            leftPenalty = std::max(leftPenalty, injury.limbPenalty(tolerance));
            break;
        case InjuryBodyPart::RightFoot:
        case InjuryBodyPart::RightLowerLeg:
        case InjuryBodyPart::RightUpperLeg:
        case InjuryBodyPart::RightAnkle:
        case InjuryBodyPart::RightKnee:
        case InjuryBodyPart::RightHip:
            rightPenalty = std::max(rightPenalty, injury.limbPenalty(tolerance));
            break;
        default: break;
        }
    }
    const float both = std::max(leftPenalty, rightPenalty);
    return {1 - both / 4, 1 - both / 2, 1 - rightPenalty / 2, 1 - leftPenalty / 2,
            1 - std::max(leftArm, rightArm) / 2, leftArm, rightArm};
}

} // namespace viewer
