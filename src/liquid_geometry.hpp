#pragma once

#include "inventory/liquid_container.hpp"
#include <glm/gtc/quaternion.hpp>
#include <vector>

namespace viewer {
struct LiquidTriangle {
    glm::vec3 a{0}, b{0}, c{0}, normal{0,1,0};
};
struct LiquidGeometry {
    // Closed liquid boundary in the item's model-local metre frame.
    std::vector<LiquidTriangle> triangles;
    // The free surface is dot(surfaceNormal, point) = surfaceOffset.
    glm::vec3 surfaceNormal{0,1,0};
    float surfaceOffset = 0;
    double volumeLitres = 0;
    bool openingWet = false;
    glm::vec3 pourPoint{0}; // Model-local point on the surface/aperture intersection.
};

// Clip the container's convex prism against a world-horizontal free surface,
// solving its height to preserve fillLitres. Rotation maps model to world.
// Pouring deliberately follows surface/column intersection: an entirely
// submerged opening without a free-surface intersection does not trigger it.
LiquidGeometry liquidGeometry(const LiquidContainerConfig& container, float fillLitres, glm::quat rotation);
} // namespace viewer
