#pragma once

#include "player_locomotion.hpp"

#include <filesystem>
#include <vector>

namespace locomotion {
struct Vertex {
    glm::vec3 position, color;
    glm::vec3 skin{}; // Two matrix indices and the weight of the second.
};
using Mesh = std::vector<Vertex>;
using Palette = std::array<glm::mat4, 14>;

// Temporary skin weights for previewing retargeted clips and solved foot contacts.
Mesh mannequin(const std::filesystem::path& privateModel);
Palette poseMatrices(const viewer::PlayerLocomotionPose& pose);
void drawContacts(Mesh& mesh, const viewer::PlayerLocomotionPose& pose);
} // namespace locomotion
