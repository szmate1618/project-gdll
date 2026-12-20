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
GroundTexture makeGroundTexture(GroundSurface surface, const std::filesystem::path& directory);
} // namespace viewer
