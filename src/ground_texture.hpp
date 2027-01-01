#pragma once

#include <glm/glm.hpp>
#include <filesystem>
#include <vector>

namespace viewer {
// Values shared with basic.frag. Only the four named surfaces receive detail.
enum class GroundSurface { None, Grass, Asphalt, Dirt, Gravel, Water };

struct GroundTexture {
    int size;
    std::vector<glm::u8vec4> pixels;
};
// Adjacent azimuths in R and G, then one overhead layer, in layer / Z / X order.
struct GrassViews {
    static constexpr int side = 512, azimuths = 16, count = azimuths + 1;
    std::vector<glm::u8vec2> pixels;
};
GrassViews loadGrassViews(const std::filesystem::path& directory);
GroundTexture makeGroundTexture(GroundSurface surface, const std::filesystem::path& directory);
} // namespace viewer
