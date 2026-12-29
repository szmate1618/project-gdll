#pragma once
#include "item_model.hpp"

namespace viewer {
// Native chopping attacks sweep two solid XY prisms and one independent
// cutting line. All points are in grip-local metres, +Y up, +X leading.
struct ChopGeometry {
    struct Prism {
        // Counterclockwise XY outline at -Z, then the matching +Z face.
        std::array<glm::vec3,8> vertices;
        glm::vec3 color;
    };
    Prism handle, head;
    BladeEdge edge;
    glm::vec3 edgeColor;
    glm::vec3 handCenter;
    glm::vec2 handRadii;
    float queryRadius;
};
}
