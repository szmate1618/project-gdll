#pragma once
#include <glm/vec3.hpp>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace viewer {
struct Model;
struct VehicleConfig;

// Measure the original near body before simplifying photographic detail.
// Pack coverage into opaque materials at all LoDs. Zero leaves the model intact.
float prepareVehiclePaint(std::vector<Model>& levels, const VehicleConfig& config);

// Multiplier for linear paint luminance. Stable for each replicated vehicle ID.
glm::vec3 vehiclePaintTint(std::size_t car, std::string_view type, float luminance);

// Six bits for the body shader. Low three select age, high three select
// the pattern of road dirt. Zero is reserved for assets without a paint mask.
std::uint8_t vehicleWeathering(std::size_t car, std::string_view type);
}
