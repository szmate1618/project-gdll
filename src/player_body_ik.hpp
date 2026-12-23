#pragma once

#include "player_rig.hpp"
#include "player_kick.hpp"

namespace viewer::playerRig {
// Overlay a front kick on a copy of the gait. The controller still owns the root.
void applyKick(PlayerLocomotionPose& pose, KickPose kick, float bodyYawDegrees);

// World-space targets resolved from the visible object, including wrist
// orientation. The final two-link solve uses the very same wrist position.
struct HandGoal {
    glm::vec3 wrist{}, elbow{}, rollAxis{};
    glm::mat3 hand{1};
    float weight = 0;
};

// The caller owns a fresh palette with pelvis, spine, chest and collars
// already placed. Adjust those joints and the visual legs as a unit.
void balanceReach(const PlayerLocomotionPose& pose, const std::array<HandGoal, 2>& goals,
                  PlayerPalette& skin, std::array<PlayerLegPose, 2>& legs, glm::vec3 transfer = {}, float hipTurn = 0);
} // namespace viewer::playerRig
