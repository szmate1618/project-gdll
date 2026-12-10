#pragma once

#include "model.hpp"
#include <array>

namespace viewer {
// One vertical rectangle. Its horizontal endpoints are in X/Z metres.
struct SceneryWall {
    glm::vec2 a, b;
    float bottom, top;
};
using SceneryTriangle = std::array<glm::vec3,3>;

// Extract only complete pairs of triangles. Coplanar unions must share
// an entire side, so a door or window opening cannot become a blocker.
std::vector<SceneryWall> sceneryWalls(const Primitive& mesh, const glm::mat4& transform);
void mergeSceneryWalls(std::vector<SceneryWall>& walls);
} // namespace viewer
