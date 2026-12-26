#pragma once
#include <glm/vec3.hpp>
#include <cstdint>
#include <string>

namespace viewer {
struct MapObjective {
    glm::vec3 position{0};
    std::string label;
    float radius = 0; // Horizontal metres. Zero denotes a point.
};
struct MapMark {
    std::uint64_t id = 0; // Session-wide stable identity; never reused.
    std::uint32_t player = 0; // Zero denotes a server-owned mission target.
    glm::vec3 position{0}; // Runtime X east/Y up/Z south metres.
};
}
