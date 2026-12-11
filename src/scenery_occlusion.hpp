#pragma once

#include "model_visibility.hpp"
#include "scenery_coverage.hpp"
#include <array>
#include <memory>

namespace viewer {
class TerrainHorizon;

enum class SceneryStage { Off, Walls, Merged, Surfaces, Bvh, Adaptive };

struct SceneryStats {
    unsigned walls = 0, roofs = 0, terrain = 0, covered = 0;
    unsigned nodes = 0, ranges = 0;
    bool bypass = false;
};

// One foreground coverage proof for one cached background rectangle. The
// immutable CPU scene must outlive this object, just like CameraOcclusion.
class SceneryOcclusion {
public:
    explicit SceneryOcclusion(const Model& model, bool scalar = false);
    ~SceneryOcclusion();
    bool prepare(const ModelVisibility& visibility, const TerrainHorizon& terrain,
                 glm::vec3 eye, const glm::mat4& view, const glm::mat4& projection,
                 float distance, int width, int height, SceneryStage stage);
    bool reusable(glm::vec3 eye, const glm::mat4& projection) const;
    bool hides(const VisibilityBounds& bounds) const;
    bool prune() const { return stage_ >= SceneryStage::Bvh; }
    bool avx2() const;
    SceneryStats stats;

private:
    struct Neighborhood;
    std::unique_ptr<Neighborhood> nearby_;
    static constexpr int columns = SceneryCoverage::columns, rows = SceneryCoverage::rows;
    using Project = bool (*)(const VisibilityBounds&, const glm::mat4&, glm::vec4&);
    static Project selectProjection(bool scalar);
    Project project_;
    SceneryCoverage coverage_;
    glm::mat4 matrix_{1}, projection_{1};
    glm::vec3 eye_{};
    glm::vec2 pad_{};
    SceneryStage stage_ = SceneryStage::Off;
};
} // namespace viewer
