#pragma once

#include "forest_geometry.hpp"

namespace viewer {
struct ScrubPlant {
    glm::vec3 root;
    float scale, height, angle;
};

// Prepare one block in one mapped patch. Each marked shrub belongs to
// exactly one successfully built volume. Unmarked shrubs keep their cards.
struct ScrubClumps {
    std::vector<bool> merged;
    std::size_t count = 0;
};
ScrubClumps appendScrubClumps(const std::vector<ScrubPlant>& shrubs, const ForestGround& ground,
                             Primitive& mesh);
} // namespace viewer
