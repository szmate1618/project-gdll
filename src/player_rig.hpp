#pragma once

#include "player_locomotion.hpp"

#include <filesystem>
#include <vector>

namespace viewer {
// GDRIG001 bind pose, in metres. Slot zero leaves unskinned debug geometry alone.
// tools/player_locomotion/prepare.py binds the matching FBX control points.
namespace playerRig {
constexpr int pelvis = 1, chest = 2, head = 3, spine = 14, neck = 15;
struct Side {
    explicit Side(int i) : s(i == 0 ? 1.f : -1.f), thigh(4 + 5 * i), collar(16 + i), hand(18 + i) {}
    float s;
    int thigh, collar, hand;
    int shin = thigh + 1, foot = thigh + 2, arm = thigh + 3, forearm = thigh + 4;
    glm::vec3 hip{.095f * s, .89f, -.025f}, knee{.13f * s, .485f, -.058f}, ankle{.163f * s, .085f, -.095f};
    glm::vec3 shoulder{.19f * s, 1.425f, -.06f}, elbow{.255f * s, 1.167f, -.085f}, wrist{.296f * s, .895f, .028f};
};
} // namespace playerRig

using PlayerPalette = std::array<glm::mat4, 20>;
PlayerPalette playerSkinMatrices(const PlayerLocomotionPose& pose, float pitchDegrees = 0,
                                 const glm::mat4& upperBodyLean = glm::mat4(1));

struct PlayerSkinVertex {
    glm::vec3 position;
    glm::vec4 joints{}, weights{1, 0, 0, 0};
};
// Authenticated, triangle-ordered bind geometry. No decrypted files on disk.
std::vector<PlayerSkinVertex> loadPlayerSkin(const std::filesystem::path& model, const std::filesystem::path& key);
} // namespace viewer
