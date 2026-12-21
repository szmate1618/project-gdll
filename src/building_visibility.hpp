#pragma once

#include "building_batch.hpp"
#include "frustum_cache.hpp"
#include "occlusion_tiles.hpp"

namespace viewer {

class TerrainHorizon;
class SceneryOcclusion;
struct BuildingVisibilityView {
    glm::mat4 projectionView{1}, projection{1};
    glm::vec3 eye{0};
    const HorizontalVisibilityRange* range = nullptr;
    bool frustumCulling = true, fixedExteriors = true, walls = true;
    const OcclusionView* occlusion = nullptr;
    const TerrainHorizon* horizon = nullptr;
    // On rectangle reuse only grouped, static batches can be skipped here.
    const HorizontalVisibilityRange* liveBatches = nullptr;
    SceneryOcclusion* scenery = nullptr;
    float cacheDistance = 0;
    const VisibilitySubset* liveSubset = nullptr;
    bool expandedCapture = false;
};

// Caller-owned scratch and temporal hints; use separate state for each camera.
struct BuildingVisibilityState {
    VisibilityQueryState temporal;
    FrustumCache frustum;
    std::vector<std::size_t> coarse;
    // Outside both the live cylinder and the wall detail range until
    // either boundary has travelled far enough to reach this batch.
    std::vector<double> outsideUntil;
    double travel = 0;
    std::uint64_t revision = 0;
    glm::vec3 eye{0};
    HorizontalVisibilityRange live{};
    float projectionScale = 0;
};

struct BuildingVisibilityStats {
    VisibilityStats coarse;
    std::size_t selectedBatches = 0, testedMembers = 0, skippedDetails = 0;
    // Selected sources omitted from the representative-only result.
    std::size_t extraSources = 0;
    std::size_t hiddenBatches = 0;
};

// Camera BVH over fixed exterior and wall batches and remaining individual scene sources.
// Owns full transformed bounds in world X-east/Y-up/Z-south metres. Nearby wall
// batches expand to original source IDs; distant batches omit facade alternatives.
// Source IDs remain authoritative for detail filtering, material and draw order.
class BuildingVisibility {
public:
    BuildingVisibility() = default;
    BuildingVisibility(const Model& model, const ModelVisibility& source,
                       const BuildingBatches& fixedExteriors, const BuildingBatches& walls);
    const VisibilityIndex& cameraIndex() const { return index_; }
    // Each batch must belong to one owner, including its facade alternatives.
    std::vector<int> cameraOwners(const std::vector<int>& drawOwners) const;
    bool empty() const { return batches_.empty(); }
    BuildingVisibilityStats query(const BuildingVisibilityView& view,
                                  std::vector<std::size_t>& visible,
                                  BuildingVisibilityState& state) const;

private:
    struct Member { VisibilityBounds bounds; std::size_t source; bool simple; };
    struct Batch {
        VisibilityBounds bounds;
        BuildingBatchDetail detail;
        std::size_t first = 0, count = 0, simpleCount = 0, firstSimple = 0;
        bool fixedExterior = false;
    };
    VisibilityIndex index_;
    std::vector<std::size_t> items_; // Source ID, or sourceCount_ + batch ID.
    std::vector<Batch> batches_;
    std::vector<bool> staticItems_;
    std::vector<Member> members_; // Contiguous per batch, ascending source IDs.
    std::size_t sourceCount_ = 0;
};

} // namespace viewer
