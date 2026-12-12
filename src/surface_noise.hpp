#pragma once

#include "ground_effect_grid.hpp"
#include <glm/common.hpp>

namespace viewer::surface {

// Periodic value noise for repeating material maps. Each power-of-two
// lattice dimension divides the tile, including across its wrapped edges.
inline float randomAt(int x, int y, int columns, int rows) {
    const auto h = groundCellSeed({x & (columns-1), y & (rows-1)});
    return float(h >> 8) / 16777216.f;
}

inline float randomAt(int x, int y, int cells) {
    return randomAt(x, y, cells, cells);
}

inline float noise(int x, int y, int size, int columns, int rows) {
    const int dx = size / columns, dy = size / rows, i = x / dx, j = y / dy;
    const float u = glm::smoothstep(0.f, float(dx), float(x % dx));
    const float v = glm::smoothstep(0.f, float(dy), float(y % dy));
    return glm::mix(glm::mix(randomAt(i,j,columns,rows), randomAt(i+1,j,columns,rows), u),
                    glm::mix(randomAt(i,j+1,columns,rows), randomAt(i+1,j+1,columns,rows), u), v);
}

inline float noise(int x, int y, int size, int cells) {
    return noise(x, y, size, cells, cells);
}

} // namespace viewer::surface
