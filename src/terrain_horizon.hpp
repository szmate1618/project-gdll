#pragma once

#include "model.hpp"
#include "visibility.hpp"
#include <array>
#include <vector>

namespace viewer {

// A continuous, opaque heightfield can hide whole building batches behind
// ridges. Only the generated grid topology is supported. World X/Z are metres.
class TerrainHorizon {
public:
    explicit TerrainHorizon(const Model& model);
    bool prepare(glm::vec3 eye, glm::vec3 forward);
    bool hides(const VisibilityBounds& box) const;
private:
    static constexpr int bins = 96;
    static constexpr std::array<double, 9> distances{40,65,100,150,200,300,450,650,900};
    std::array<std::array<float, bins>, distances.size()> slopes_;
    glm::dvec2 origin_{}, step_{}, forward_{}, right_{};
    glm::dvec3 eye_{};
    int columns_ = 0, rows_ = 0;
    std::vector<float> heights_;
    bool ready_ = false;
};
} // namespace viewer
