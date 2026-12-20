#pragma once

#include "forest_layer.hpp"

namespace viewer {

struct ForestTreeVisibilityStats : VisibilityStats {
    std::size_t queriedPatches = 0;
};

// Keep one history per viewing volume and bounds index. Groups can disappear
// from queries as forest detail selection changes without invalidating hints.
struct ForestTreeVisibilityQueryState {
    std::vector<VisibilityQueryState> groups;
};

// Immutable indexes over ordinary trees and each patch's generated/detected
// trees. Bounds include the complete transformed asset, including padding.
class ForestTreeVisibility {
public:
    ForestTreeVisibility() = default;
    ForestTreeVisibility(const std::vector<TreeInstance>& trees,
                         const std::vector<ForestPatch>& patches,
                         const std::vector<VisibilityBounds>& renderingBounds = {});
    // Only trees outside patches have a persistent representation in the atlas.
    const std::vector<std::size_t>& ordinaryTrees() const { return groups_.at(0).trees; }
    const VisibilityIndex& ordinaryIndex() const { return groups_.at(0).index; }
    // Returns original TreeLayer indices. Volume-only patches never enter a
    // tree index. A shadow caller supplies its own light projection/view.
    ForestTreeVisibilityStats query(const glm::mat4& projectionView,
        const std::vector<bool>& detailedPatches, bool culling,
        std::vector<std::size_t>& visible, const HorizontalVisibilityRange* range = nullptr,
        ForestTreeVisibilityQueryState* temporal = nullptr,
        const VisibilitySubset* ordinary = nullptr) const;

private:
    friend class GpuTrees;
    friend class TreeFrustumCache;
    struct Group {
        std::vector<std::size_t> trees;
        VisibilityBounds bounds;
        VisibilityIndex index;
    };
    // Group zero contains trees outside forests; subsequent groups are patches.
    std::vector<Group> groups_;
};

// One camera's reusable cut through the forest BVHs. Each branch has its
// own motion limits for the frustum and the optional horizontal range.
// The referenced forest must stay alive and unchanged throughout use.
class TreeFrustumCache {
public:
    explicit TreeFrustumCache(const ForestTreeVisibility& forest) : forest_(forest) {}
    TreeFrustumCache(ForestTreeVisibility&&) = delete;
    ForestTreeVisibilityStats query(const glm::mat4& projectionView, glm::vec3 eye,
        const std::vector<bool>& detailedPatches, std::vector<std::size_t>& visible,
        const HorizontalVisibilityRange* range = nullptr);

private:
    // Checks 0..5 denote a single remaining clip plane.
    enum Check : std::uint8_t { Circle = 6, All, Inside, Outside };
    struct Branch {
        double planeLimit = 0, rangeLimit = 0;
        std::uint8_t plane = All, radial = Circle;
    };
    struct Patch {
        std::vector<Branch> branches;
        std::vector<std::size_t> ids; // global tree IDs in BVH order
    };
    const ForestTreeVisibility& forest_;
    std::vector<Patch> patches_;
    glm::vec3 anchor_{0};
    std::array<glm::vec4, 6> planes_{};
    HorizontalVisibilityRange range_{};
    double planeTravel_ = 0, rangeTravel_ = 0;
    float farRadius_ = 0;
    void advance(const Frustum&, glm::vec3 eye, const HorizontalVisibilityRange*);
    void classifyPlanes(const VisibilityBounds&, Branch&) const;
    void classifyRange(const VisibilityBounds&, Branch&) const;
    void visit(const ForestTreeVisibility::Group&, Patch&, std::size_t node, const Frustum&,
               const HorizontalVisibilityRange*, std::vector<std::size_t>&, ForestTreeVisibilityStats&);
};

} // namespace viewer
