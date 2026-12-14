#pragma once

#include "player_body_pose.hpp"
#include "player_rig.hpp"

namespace viewer {
// Group whole triangles once at upload. Both views share the same wrist seam.
// The normal model retains open fingers for all other actions.
struct PlayerFistMesh {
    using Mesh = std::vector<PlayerSkinVertex>;
    Mesh torso;
    std::array<Mesh, 2> arms, open, closed;
    explicit PlayerFistMesh(const Mesh& skin);
};

// World-space palm and elbow from the solved arm. Hand orientation uses the
// side's palm frame, so the same fist fits both the rig and first person.
PlayerUpperBody::Target punchTarget(const PlayerBodyPose& pose, int hand);
PlayerPalette firstPersonPunchMatrices(const PlayerBodyPose& pose, glm::vec3 viewDirection);
} // namespace viewer
