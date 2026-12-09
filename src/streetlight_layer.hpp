#pragma once

#include <filesystem>
#include <vector>
#include <glm/glm.hpp>

namespace viewer {

// Runtime Y-up metres. Pool triangles follow the terrain, with a small
// clearance over the road. Broken lamps have no entry in this layer.
struct Streetlight {
    glm::vec3 bulb;
    glm::vec2 center;
    float radius, phase;
    bool flicker;
    std::vector<glm::vec3> pool;
};

// The caller has already checked the pole manifest against the map.
std::vector<Streetlight> loadStreetlights(const std::filesystem::path& poles);

} // namespace viewer
