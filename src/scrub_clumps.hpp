#pragma once

#include "forest_geometry.hpp"
#include <cmath>

namespace viewer {
struct ScrubPlant {
    glm::vec3 root;
    float scale, height, angle;

    glm::vec3 center() const { return root+glm::vec3(0,height*.5f,0); }

    glm::mat3 rotation() const {
        const float c = std::cos(angle), s = std::sin(angle);
        return {{c,0,s},{0,1,0},{-s,0,c}};
    }
};

// Prepare one block in one mapped patch. Each marked shrub belongs to
// exactly one successfully built volume. Unmarked shrubs keep their cards.
struct ScrubClumps {
    std::vector<bool> merged;
    std::size_t count = 0;
};
ScrubClumps appendScrubClumps(const std::vector<ScrubPlant>& shrubs, const ForestGround& ground,
                             Primitive& mesh, std::vector<glm::vec4>& anchors);
} // namespace viewer
