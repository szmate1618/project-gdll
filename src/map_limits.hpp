#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace viewer {

// Inside faces in metres along the ground's two horizontal axes. Generated
// towns have the identity basis (X east, Z south). An imported level can yaw
// its ground node. Height is unrestricted, including during jumps and falls.
struct MapLimits {
    glm::vec2 minimum, maximum;
    glm::mat2 basis{1}; // Orthonormal columns in world X/Z.

    glm::vec2 project(glm::vec3 point) const {
        return glm::transpose(basis) * glm::vec2(point.x, point.z);
    }

    glm::vec3 world(glm::vec2 point, float y = 0) const {
        const auto xz = basis * point;
        return {xz.x, y, xz.y};
    }

    bool contains(glm::vec3 point, float margin = 0) const {
        const auto p = project(point);
        return p.x >= minimum.x + margin && p.x <= maximum.x - margin &&
               p.y >= minimum.y + margin && p.y <= maximum.y - margin;
    }

    // Project the three local axes directly onto the wall normals. A world
    // AABB would push a car away from a rotated wall even when aligned with it.
    glm::vec2 projectedHalfExtents(glm::vec3 half, glm::quat rotation) const {
        const auto axes = glm::mat3_cast(rotation);
        glm::vec2 extent(0);
        for (int i = 0; i < 3; ++i) extent += glm::abs(project(axes[i])) * half[i];
        return extent;
    }

    glm::vec3 constrain(glm::vec3 point, glm::vec2 extent) const {
        const auto inset = glm::min(extent, (maximum - minimum) * .5f);
        const auto p = project(point);
        return point + world(glm::clamp(p, minimum + inset, maximum - inset) - p);
    }

    glm::vec3 constrain(glm::vec3 point, float margin = 0) const {
        return constrain(point, glm::vec2(margin));
    }

    // Translate a world-space AABB together, preserving offsets between parts.
    // Center on an axis if the object is wider than a very small test map.
    glm::vec3 correction(glm::vec2 low, glm::vec2 high) const {
        const auto mid = (low + high) * .5f;
        const glm::vec3 center(mid.x, 0, mid.y);
        const auto half = (high - low) * .5f;
        const glm::vec2 extent(glm::dot(glm::abs(basis[0]), half), glm::dot(glm::abs(basis[1]), half));
        return constrain(center, extent) - center;
    }
};

} // namespace viewer
