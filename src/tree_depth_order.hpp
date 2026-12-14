#pragma once

#include "visibility.hpp"
#include <cstdint>

namespace viewer {

// Stable front-to-back bands for alpha-masked vegetation. Take a snapshot of
// the final authored bounds (including wind padding) once at tree upload.
class TreeDepthOrder {
public:
    TreeDepthOrder() = default;
    explicit TreeDepthOrder(const std::vector<VisibilityBounds>& bounds);

    // Unit forward direction in world space (X east, Y up, Z south).
    // Uses 8 m camera-depth bands; all depths >=1016 m share the last band.
    void sort(std::vector<std::size_t>& instances, glm::vec3 eye, glm::vec3 forward);
private:
    // One four-float load per selected tree. W is padding.
    std::vector<glm::vec4> centers_;
    // Reused across frames. Only indices move, never instance matrices.
    std::vector<std::size_t> scratch_;
    std::vector<std::uint8_t> bands_;
};

} // namespace viewer
