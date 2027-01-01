#pragma once

#include <glm/glm.hpp>
#include <cstdint>
#include <vector>

namespace viewer {
struct HouseFloorplan;

// A positive texel proves horizontal containment for its entire area.
// Zero means the shader must still check the footprint and courtyard rings.
struct InteriorSunMask {
    static constexpr int side = 256;
    glm::vec4 grid{}; // World X/Z origin in metres, then texels per metre.
    std::vector<std::uint8_t> texels;
};

InteriorSunMask buildInteriorSunMask(const HouseFloorplan& plan);
} // namespace viewer
