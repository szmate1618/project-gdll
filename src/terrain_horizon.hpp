#pragma once

#include "model.hpp"
#include "visibility.hpp"
#include <array>
#include <vector>

namespace viewer {

// Only continuous stretches of the opaque generated grid can hide buildings.
// Water patches leave the original samples in place but replace some faces.
class TerrainHorizon {
public:
    explicit TerrainHorizon(const Model& model);
    bool supported() const { return !heights_.empty(); }
    bool completeGrid() const { return supported() && cuts_.empty(); }
    // For a distant capture, start beyond the split plus the largest
    // horizontal terrain chunk diagonal. The foreground is absent there.
    bool prepare(glm::vec3 eye, glm::vec3 forward, double farStart = 0);
    bool hides(const VisibilityBounds& box) const;
    // Inclusive vertex bounds of a local patch in the validated source grid.
    bool patch(glm::vec3 eye, float radius, glm::ivec2& lo, glm::ivec2& hi, int& stride) const;
private:
    bool intact(glm::ivec2 lo, glm::ivec2 hi) const;
    static constexpr int bins = 96;
    static constexpr std::array<double, 9> direct{40,65,100,150,200,300,450,650,900};
    static constexpr std::array<double, 9> distant{0,100,200,350,525,750,1050,1500,2100};
    std::array<double, direct.size()> distances_;
    using Slopes = std::array<float, bins>;
    std::array<Slopes, direct.size()> slopes_, priorUpper_;
    bool capture_ = false;
    glm::dvec2 origin_{}, step_{}, forward_{}, right_{};
    glm::dvec3 eye_{};
    int columns_ = 0, rows_ = 0;
    std::vector<float> heights_;
    std::vector<int> cuts_; // Summed-area table of cells missing either triangle.
    bool ready_ = false;
};
} // namespace viewer
