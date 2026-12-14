#pragma once

#include "player_health.hpp"
#include "player_punch.hpp"

#include <algorithm>

namespace viewer {

// Derived from the current medical records. No timers or injury IDs need
// to be carried separately through healing or multiplayer snapshots.
struct PlayerInjuryArms {
    struct Arm {
        float hand = 0, forearm = 0, upperArm = 0;

        float punchStrength() const { return 1 - .5f * hand; }
        float gripStrength() const { return 1 - .4f * hand; }
        float returnTimeScale() const { return 1 + upperArm; }
        float blockStamina() const { return blockCost * (1 + forearm); }
    } left, right;

    const Arm& arm(bool useRight) const { return useRight ? right : left; }
    bool canGuard(float stamina) const {
        return stamina >= std::min(left.blockStamina(), right.blockStamina());
    }
};

inline PlayerInjuryArms playerInjuryArms(const PlayerHealth& health) {
    using Part = InjuryBodyPart;
    PlayerInjuryArms arms;
    const float tolerance = health.attributes().baseStats().painTolerance;
    for (const auto& injury : health.injuries()) {
        const float penalty = injury.limbPenalty(tolerance);
        // Use the worst wound per function, as for legs. Repeated blocks
        // accumulate on the absorbing forearm up to twice the base cost.
        switch (injury.bodyPart()) {
        case Part::LeftHand: case Part::LeftWrist:
            arms.left.hand = std::max(arms.left.hand, penalty);
            break;
        case Part::RightHand: case Part::RightWrist:
            arms.right.hand = std::max(arms.right.hand, penalty);
            break;
        case Part::LeftForearm:
            arms.left.forearm = std::min(1.f, arms.left.forearm + penalty);
            break;
        case Part::RightForearm:
            arms.right.forearm = std::min(1.f, arms.right.forearm + penalty);
            break;
        case Part::LeftElbow: case Part::LeftUpperArm: case Part::LeftShoulder:
            arms.left.upperArm = std::max(arms.left.upperArm, penalty);
            break;
        case Part::RightElbow: case Part::RightUpperArm: case Part::RightShoulder:
            arms.right.upperArm = std::max(arms.right.upperArm, penalty);
            break;
        default: break;
        }
    }
    return arms;
}

} // namespace viewer
