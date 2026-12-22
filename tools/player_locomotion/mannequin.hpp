#pragma once

#include "player_rig.hpp"
#include "player_clothing.hpp"

#include <filesystem>
#include <vector>

namespace locomotion {
struct Vertex {
    glm::vec3 position, color;
    glm::vec4 joints{}, weights{1, 0, 0, 0};
};
using Mesh = std::vector<Vertex>;

Mesh mannequin(const std::filesystem::path& model, const std::filesystem::path& key);
Mesh dressedPlayer(const std::filesystem::path& model, const std::filesystem::path& key,
                   const viewer::PlayerOutfit& outfit);
struct Parcel;
void drawParcel(Mesh& mesh, const Parcel& box);
void drawContacts(Mesh& mesh, const viewer::PlayerLocomotionPose& pose);
} // namespace locomotion
