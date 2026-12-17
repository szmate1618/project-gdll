#pragma once
#include <glm/vec3.hpp>
#include <cstddef>
#include <string_view>
#include <vector>

namespace viewer {
struct Model;
struct VehicleConfig;

// Inspect the near body once and pack paint coverage into the opaque
// materials of all levels before GPU upload. Zero means keep the original.
float prepareVehiclePaint(std::vector<Model>& levels, const VehicleConfig& config);

// Multiplier for linear paint luminance. Stable for each replicated vehicle ID.
glm::vec3 vehiclePaintTint(std::size_t car, std::string_view type, float luminance);
}
