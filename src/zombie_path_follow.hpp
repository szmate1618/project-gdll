#pragma once

#include "zombie_navmesh.hpp"
#include <glm/vec2.hpp>
#include <cstddef>
#include <vector>
#include <glm/vec3.hpp>

namespace viewer::steering {

// One directed leg in a borrowed, contiguous array. A patrol can retrace
// the same corners without copying points or rerunning the path search.
struct PathSection {
    const navmesh_path::Point* data;
    std::size_t size;
    bool reversed = false;
    const navmesh_path::Point& operator[](std::size_t i) const {
        return data[reversed ? size - 1 - i : i];
    }
};

struct FollowState {
    std::size_t segment = 0; // Index of the current segment's starting waypoint.
    bool arrived = false;
};
struct ApproximatePathStep {
    glm::vec2 position{0};
    float travel = 0;
    bool arrived = false, nearSleeper = false;
};
// Sleep-only route-distance advancement. Tests every traversed segment against
// sleepers, including corners, and leaves progress unchanged on an approach.
// No obstacle, mesh, crowd, ground or steering queries occur here.
ApproximatePathStep advancePathApproximate(PathSection points,
    glm::vec2 position, float distance, FollowState& state, const std::vector<glm::vec3>& sleepers, float wakeRadius);
inline ApproximatePathStep advancePathApproximate(const navmesh_path::Point* points, std::size_t count,
    glm::vec2 position, float distance, FollowState& state, const std::vector<glm::vec3>& sleepers, float wakeRadius) {
    return advancePathApproximate({points, count}, position, distance, state, sleepers, wakeRadius);
}

// Horizontal X/Z velocity in world meters/second. Borrowed points must remain
// valid for this call. Reset state for a replacement path. No allocation or
// physical movement occurs here; the caller applies steering and collisions.
// Stops within 0.15 m of the actual final position and caps each step to its
// target to avoid overshoot. A mesh validates proximity/passed-corner shortcuts.
// Without a mesh, corners advance only once reached to floating-point precision.
// Invalid/empty input stops safely; an empty path is not an arrival.
glm::vec2 followPath(PathSection points,
                     glm::vec2 position, float speed, float dt, FollowState& state,
                     const navmesh_path::Mesh* mesh = nullptr);
inline glm::vec2 followPath(const navmesh_path::Point* points, std::size_t count,
                            glm::vec2 position, float speed, float dt, FollowState& state,
                            const navmesh_path::Mesh* mesh = nullptr) {
    return followPath({points, count}, position, speed, dt, state, mesh);
}

} // namespace viewer::steering
