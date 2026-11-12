#pragma once

#include <glm/vec2.hpp>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace viewer {
// Convex, counterclockwise X/Z polygons in model-local metres. The cavity is
// the footprint extruded from bottom to top; the opening extends inward by
// openingDepth and outward through the raised rim.
struct LiquidContainerConfig {
    float capacityLitres = 0, initialFillLitres = 0, densityKgPerLitre = .74f;
    std::vector<glm::vec2> footprint;
    float bottom = 0, top = 0;
    std::vector<glm::vec2> opening;
    float rimHeight = 0, openingDepth = .005f;
    std::string liquidId = "gasoline"; // Stable material identifier, used by soaked_<liquid> tags.
};
void validateLiquidContainer(const LiquidContainerConfig& config);
std::optional<LiquidContainerConfig> loadLiquidContainerConfig(const std::filesystem::path& file);
} // namespace viewer
