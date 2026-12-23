#pragma once

#include "player_body_pose.hpp"
#include "player_clothing.hpp"
#include "player_rig.hpp"

namespace viewer {
// Fit clothing once at upload and partition the body for animation. Both views
// share the cuff on the arm and swap the open and closed meshes at its rim.
struct PlayerFistMesh {
    using Mesh = std::vector<PlayerSkinVertex>;
    Mesh torso;
    std::array<Mesh, 2> arms, open, closed;
    explicit PlayerFistMesh(Mesh skin, const PlayerOutfit& outfit = playerOutfit());
    // Curl the fingers around a steering rim or rail. Keep the cuff and
    // the palm contact frame shared with the open hand.
    Mesh grip(int side) const;
};

// World-space palm and elbow from the solved arm. Hand orientation uses the
// side's palm frame, so the same fist fits both the rig and first person.
PlayerUpperBody::Target punchTarget(const PlayerBodyPose& pose, int hand);
PlayerPalette firstPersonPunchMatrices(const PlayerBodyPose& pose, glm::vec3 viewDirection);
} // namespace viewer
