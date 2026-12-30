#pragma once

#include "tree_layer.hpp"

namespace viewer {

// Daytime brightness at 20% and 95% of visible tree height. Runtime Y is up;
// baseY is the authoritative instance's foot height, not padded geometry bounds.
struct TreeCanopyShade {
    float baseY = 0;
    float inverseHeight = 1;
    float lowerLight = 1;
    float upperLight = 1;
};
static_assert(sizeof(TreeCanopyShade) == 4 * sizeof(float), "Canopy attribute must contain four packed floats");

// Static, camera-independent approximation of neighboring canopy cover. Uses
// visible crown dimensions, excluding each tree's own cards; no asset mutation.
// Builds a temporary spatial index once, with no per-frame neighbor queries.
std::vector<TreeCanopyShade> estimateTreeCanopyShade(const std::vector<TreeInstance>& trees);

// World X/Z -> (position - origin) * scale. R is the share of obstructed
// skylight, G is the highest crown (world Y = height.x + G * height.y).
// The second channel lets hills and elevated surfaces rise out of the shade.
struct CanopyMap {
    glm::ivec2 size{0};
    glm::vec2 origin{0}, scale{0}, height{0};
    std::vector<glm::u8vec2> texels;
};
CanopyMap buildCanopyMap(const std::vector<TreeInstance>& trees, int maxSide);

} // namespace viewer
