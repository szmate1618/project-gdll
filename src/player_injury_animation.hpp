#pragma once

#include "player_body_pose.hpp"

namespace viewer {
struct PlayerInjuryMovement;

// Visual offsets in metres and radians, positive lateral values to the right.
struct PlayerLimp {
    float shift = 0, dip = 0, lean = 0;
};
glm::vec2 playerLegInjury(const PlayerInjuryMovement& movement);
PlayerLimp playerLimp(glm::vec2 injury, float stridePhase, float speed, float posture);

// Keep display offsets out of the poses used to locate hits and solve punches.
float armLowering(const PlayerBodyPose& pose, int hand);
PlayerBodyPose displayArms(const PlayerBodyPose& pose);
} // namespace viewer
