#pragma once

#include "spray_paint.hpp"

namespace viewer {
struct PaintVertex {
    glm::vec3 position, normal;
    glm::vec4 brush; // Along, across and length in radii (-1 for a bullet crater), plus stable grain seed.
    glm::vec4 tint;
};
// Append just the portions supported by local triangles. Output is CCW
// facing the spraying player, including the inside of double-sided walls.
void appendPaintGeometry(const CollisionWorld& world,const PaintStroke& stroke,
                         std::size_t index,std::vector<PaintVertex>& output);
void appendBulletGeometry(const CollisionWorld& world,const BuildingHit& hit,
                          std::uint32_t seed,std::vector<PaintVertex>& output);
} // namespace viewer
