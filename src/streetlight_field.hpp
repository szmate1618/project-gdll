#pragma once

#include "streetlight_layer.hpp"
#include "visibility.hpp"
#include <optional>

namespace viewer {

// World-aligned lookup for moving surfaces. Two layers hold the chosen pool
// (center XZ, ground Y, inverse radius squared) and bulb (XYZ, flicker phase).
class StreetlightField {
public:
    static constexpr int size = 256;
    static constexpr float samplesPerMeter = 2.f;
    // Recenter in 16 m steps with enough overlap to avoid churn at cell boundaries.
    bool update(glm::vec3 eye, const VisibilityIndex& index, const std::vector<Streetlight>& lamps);
    bool nearby(glm::vec3 eye, const std::vector<Streetlight>& lamps) const;
    glm::vec2 origin() const { return *origin_; }
    const std::vector<glm::vec4>& pixels() const { return pixels_; }
private:
    std::optional<glm::vec2> origin_;
    std::vector<std::size_t> candidates_;
    std::vector<glm::vec4> pixels_;
    void rasterize(const Streetlight& lamp, glm::vec3 a, glm::vec3 b, glm::vec3 c);
};

} // namespace viewer
