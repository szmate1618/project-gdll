#pragma once

#include <glm/vec3.hpp>
#include <initializer_list>
#include <string_view>

namespace viewer {
struct ImageData;
struct WheelFace { float x,y,rx,ry; }; // Same 256-unit UV grid as paint exclusions.

// Simplify the known photographic atlases and inserts after measuring paint.
// Returns true if lower detail levels need the new RGB as well as coverage.
bool paintVehiclePhoto(ImageData& atlas, std::string_view type, glm::vec3 base,
                       std::initializer_list<WheelFace> wheels);
}
