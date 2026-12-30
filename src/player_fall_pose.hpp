#pragma once

#include "player_fall.hpp"
#include "player_rig.hpp"
#include "zombie_ragdoll.hpp"

namespace viewer {
using PlayerParts = std::array<glm::mat4, ragdollPartCount>;
RagdollPose playerSkeleton(const PlayerParts& parts);
PlayerParts physicalParts(const PlayerPalette& palette);
PlayerPalette physicalPalette(const PlayerParts& parts);
PhysicalPlayerPose playerLaunchPose(glm::vec3 pelvis, float yaw, float progress = 1.f);
// Pelvis centre in world metres. Positive pitch tips the head forward.
PhysicalPlayerPose playerFallPose(glm::vec3 pelvis, float yaw, float pitch, float crouch, float curl);
}
