#pragma once

#include "player_locomotion.hpp"

#include <filesystem>
#include <optional>
#include <vector>

namespace viewer {
// GDRIG001 bind pose, in metres. Slot zero leaves unskinned debug geometry alone.
// tools/player_locomotion/prepare.py binds the matching FBX control points.
namespace playerRig {
// Upright player's boot, including pitch and roll, at the sole below the ankle.
glm::mat4 soleFrame(const PlayerFootPose& foot);
constexpr int pelvis = 1, chest = 2, head = 3, spine = 14, neck = 15;
struct Side {
    explicit Side(int i) : s(i == 0 ? 1.f : -1.f), thigh(4 + 5 * i), collar(16 + i), hand(18 + i) {}
    float s;
    int thigh, collar, hand;
    int shin = thigh + 1, foot = thigh + 2, arm = thigh + 3, forearm = thigh + 4;
    glm::vec3 hip{.095f * s, .89f, -.025f}, knee{.13f * s, .485f, -.058f}, ankle{.163f * s, .085f, -.095f};
    glm::vec3 collarBase{.045f * s, 1.43f, -.04f};
    glm::vec3 shoulder{.19f * s, 1.425f, -.06f}, elbow{.255f * s, 1.167f, -.085f}, wrist{.296f * s, .895f, .028f};
    glm::vec3 palm = wrist + glm::vec3{0, -.082f, .02f};
    // Palm space to bind pose. +Y follows the fingers, +Z faces the object.
    glm::mat3 palmFrame() const {
        const auto fingers = glm::normalize(palm - wrist);
        const glm::vec3 inward{-s, 0, 0};
        return {glm::cross(fingers, inward), fingers, inward};
    }
};
} // namespace playerRig

// Presentation only. Yaw is relative to the moving torso, pitch is positive
// up. Physical hand targets are already in world metres, including lean.
struct PlayerUpperBody {
    float yawOffset = 0, pitch = 0, reach = 0;
    float torsoFollow = 1; // Fraction of the usual chest motion when looking around.
    glm::mat4 lean{1};
    struct Target {
        glm::vec3 palm{}, elbow{};
        float weight = 0;
        std::optional<glm::quat> orientation; // Palm space to world, when the contact supplies it.
    };
    std::array<Target, 2> targets;
    // Signed lead hand (+right), overall extension and defensive compression.
    float punchTurn = 0, punchReach = 0, brace = 0;
    glm::vec2 armInjury{}; // Left/right free-arm weights, before contact IK.
};

using PlayerPalette = std::array<glm::mat4, 20>;
PlayerPalette playerSkinMatrices(const PlayerLocomotionPose& pose, const PlayerUpperBody& body = {});

// World metres. The three central landmarks come first, followed by
// left/right shoulders and left/right knees for testing partial cover.
struct PlayerSightPoints {
    std::array<glm::vec3, 7> points;
};
PlayerSightPoints playerSightPoints(const PlayerPalette& bones);

struct PlayerSkinVertex {
    glm::vec3 position;
    glm::vec4 joints{}, weights{1, 0, 0, 0};
    glm::vec4 garment{}; // RGB and coverage. Zero keeps skin or character paint.
    unsigned short controlPoint = 0xffff; // Original bind index, before expanding triangles.
    unsigned char fabric = 0; // Fitted body panel, zero for plain materials.
};
// Authenticated, triangle-ordered bind geometry. No decrypted files on disk.
std::vector<PlayerSkinVertex> loadPlayerSkin(const std::filesystem::path& model, const std::filesystem::path& key);
} // namespace viewer
