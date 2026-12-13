#pragma once

#include <glm/glm.hpp>

namespace viewer {
struct Primitive;

// Visual steps and player contacts share this frame in world metres. The
// two landing edges have risers, so there is one fewer tread than risers.
struct StairFlight {
    StairFlight(glm::vec3 bottom, glm::vec3 top, float width);

    glm::vec3 bottom, uphill, right;
    float halfWidth, run, rise, depth;
    int treads;

    float along(glm::vec3 p) const { return glm::dot(p - bottom, uphill); }
    float rampHeight(float distance) const;
    float treadHeight(float distance) const;
    void appendSteps(Primitive& mesh) const;
};
} // namespace viewer
