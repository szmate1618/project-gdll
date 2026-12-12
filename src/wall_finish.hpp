#pragma once

#include "model.hpp"

#include <string_view>

namespace viewer {

struct WallPaint {
    WallFinish finish;
    glm::u8vec3 color; // Linear RGB, shared by the near and distant meshes.
};

WallPaint wallPaint(std::string_view buildingType, std::uint32_t seed);
ImageData wallPattern();

} // namespace viewer
