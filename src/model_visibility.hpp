#pragma once

#include "model.hpp"
#include "visibility.hpp"

namespace viewer {

// Shared by per-building LoD selection and conservative whole-cell batching.
// A zero range has no detail alternative. Projection includes scope magnification.
float buildingDetailRange(float range, const glm::mat4& projection);
bool buildingDetailsNear(const VisibilityBounds& bounds, float range,
                         glm::vec3 eye, const glm::mat4& projection);

// Caches full transformed source-draw bounds at construction. Each draw
// transform is applied to its primitive bounds exactly once; query results are
// original Model::draws indices for direct GPU-draw lookup.
class ModelVisibility {
public:
    ModelVisibility() = default;
    explicit ModelVisibility(const Model& model);
    VisibilityStats query(const glm::mat4& projectionView,
                          std::vector<std::size_t>& visible,
                          const HorizontalVisibilityRange* range = nullptr,
                          bool frustumCulling = true,
                          VisibilityQueryState* temporal = nullptr) const;
    // Filter existing BVH results by nearest transformed bounds, accounting for
    // perspective magnification. Also used when frustum culling is disabled.
    void filterDetails(const glm::vec3& eye, const glm::mat4& projection,
                       std::vector<std::size_t>& visible) const;
    const VisibilityIndex& index() const { return index_; }
    float detailDistance(std::size_t draw) const { return detailDistances_.at(draw); }
    const VisibilityBounds& detailBounds(std::size_t draw) const { return detailBounds_.at(draw); }
    const VisibilityBounds& drawBounds(std::size_t draw) const { return drawBounds_.at(draw); }
    void query(const VisibilityBounds& region, std::vector<std::size_t>& visible) const { index_.query(region, visible); }

private:
    VisibilityIndex index_;
    std::vector<VisibilityBounds> drawBounds_;
    std::vector<VisibilityBounds> detailBounds_;
    std::vector<float> detailDistances_;
    std::vector<bool> lowDetails_;
};

} // namespace viewer
