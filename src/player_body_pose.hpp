#pragma once
#include "player_punch.hpp"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>

namespace viewer {
enum class PlayerBodyPart : std::size_t {
    hip, lowerTorso, upperTorso, leftUpperArm, leftLowerArm, leftFist,
    rightUpperArm, rightLowerArm, rightFist, count
};
constexpr std::size_t playerBodyPartCount = static_cast<std::size_t>(PlayerBodyPart::count);

// Snapshot in world meters (X east, Y up, Z south). Each matrix transforms a
// unit cube, including its dimensions. Injury location uses the authority's
// current pose. Clients may translate the pose to their predicted eye for display.
struct PlayerBodyPose {
    std::array<glm::mat4, playerBodyPartCount> parts{};
    glm::vec3 eye{0};
    std::uint8_t striking = 0, returning = 0; // Left bit 0, right bit 1.
    bool enabled = false;
    std::array<PunchStyle, 2> styles{};
    bool nextRight = true;
    std::uint8_t ready = 0; // Independent hand availability, including bounded returns.
    float guard = 0, recoil = 0; // Raised guard and contact response, both in [0,1].
    PunchOutcome outcome = PunchOutcome::none;
    // Presentation weights only. Free arms also use these when the fists
    // body is disabled. Neither value changes the solved boxes above.
    glm::vec2 armInjury{0}; // Left, right.
    float guardBreak = 0;
};
bool validPlayerBodyPose(const PlayerBodyPose& pose);
PlayerBodyPose interpolatePlayerBodyPose(const PlayerBodyPose& a, const PlayerBodyPose& b, float t);
} // namespace viewer
