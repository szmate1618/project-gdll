#pragma once

#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <map>
#include <string>

namespace viewer {
// Seat-eye frame in metres. X right, Y up, -Z forward. Positive tilt
// inclines the top of the rim away from the driver.
struct PlayerSeatFit {
    float floorDepth;
    glm::vec3 wheelCenter{0, -.31f, -.425f};
    float wheelRadius = .175f, tiltDegrees = 16.26f;
    float ankleReach = .615f; // Forward from the eye, allowing room for toes at the firewall.
    static constexpr float gripRadius = .015f;

    // Both hands and the wheel use this frame. Turn about the local shaft
    // before applying rake, within the two-handed range of the seated rig.
    glm::quat wheelOrientation(float steering) const {
        const float turn = std::clamp(steering * 1.65f, -.9f, .9f);
        return glm::angleAxis(-glm::radians(tiltDegrees), glm::vec3(1,0,0)) *
               glm::angleAxis(turn, glm::vec3(0,0,1));
    }
    glm::mat4 wheelTransform(glm::vec3 eye, float steering) const {
        auto transform = glm::mat4_cast(wheelOrientation(steering));
        transform[3] = {eye + wheelCenter, 1};
        return transform;
    }
};
using PlayerSeatFits = std::map<std::string, PlayerSeatFit>;
PlayerSeatFits loadPlayerSeatFits(const std::filesystem::path& path);

// Each road wheel spins around local Y. Average the front axle directions
// in the chassis frame to ignore spin, suspension travel, body roll and yaw.
inline float frontAxleSteering(const glm::mat3& chassis, const std::array<glm::mat4,4>& wheels) {
    const auto axle = glm::transpose(chassis) * (glm::vec3(wheels[0][1]) + glm::vec3(wheels[1][1]));
    return std::atan2(-axle.z, axle.x);
}
} // namespace viewer
