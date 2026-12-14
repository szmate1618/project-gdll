#pragma once

#include "player_body_pose.hpp"
#include "player_injury.hpp"

namespace viewer {
class FPSController;

// Current simulation pose in world meters. Free flight uses a virtual upright
// player. Body yaw, including collision-limited turns, determines left/right.
struct PlayerHitPose {
    glm::vec3 feet{0};
    float yawDegrees = -90;
    float eyeHeight = 1.7f;
    glm::vec3 leanOffset{0};
    float posture = 0; // 0 standing, 1 crouched, 2 prone.
    float standingEyeHeight = 1.7f;
    float proneLength = 1.f;
};

PlayerHitPose playerHitPose(const FPSController& player);
// Called only for accepted hits. These landmarks never change attack reach.
InjuryBodyPart playerHitLocation(const PlayerHitPose& player, glm::vec3 contact,
                                 const PlayerBodyPose& body = {});
InjuryBodyPart guardingForearm(const PlayerBodyPose& body, glm::vec3 contact);
} // namespace viewer
