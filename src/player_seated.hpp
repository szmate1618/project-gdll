#pragma once

#include "player_rig.hpp"
#include <map>
#include <string>

namespace viewer {
// Seat-eye frame in metres. X right, Y up, -Z forward. Positive tilt
// inclines the top of the rim away from the driver.
struct PlayerSeatFit {
    float floorDepth;
    glm::vec3 wheelCenter{0, -.31f, -.425f};
    float wheelRadius = .175f, tiltDegrees = 16.26f;
};
using PlayerSeatFits = std::map<std::string, PlayerSeatFit>;
PlayerSeatFits loadPlayerSeatFits(const std::filesystem::path& path);
// Steering is the front axle angle in radians, positive to the driver's left.
PlayerPalette seatedPlayerSkinMatrices(PlayerUpperBody body, const PlayerSeatFit& fit, bool driver, float steering = 0);
} // namespace viewer
