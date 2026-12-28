#pragma once

#include "model.hpp"
#include "model_visibility.hpp"
#include "foundation_cover.hpp"

#include <limits>

namespace viewer {

inline constexpr std::size_t noBuildingBatch = std::numeric_limits<std::size_t>::max();

struct BuildingBatchDetail {
    // Union of full alternative-group bounds, with the largest switch distance.
    // Being beyond this conservative volume guarantees every member is far.
    VisibilityBounds bounds{glm::vec3(std::numeric_limits<float>::max()),
                            glm::vec3(std::numeric_limits<float>::lowest())};
    float distance = 0;
};

struct BuildingBatches {
    std::vector<Primitive> meshes;
    // Original draw indices remain authoritative for visibility and doors.
    std::vector<std::size_t> batchForDraw;
    std::vector<BuildingBatchDetail> details;
};

// Individual draws and merged cells must use the same local-space normals.
// The returned mesh borrows the source or scratch storage until the next call.
class WallUploadMesh {
public:
    explicit WallUploadMesh(const Model& model) : model_(model), cover_(model) {}
    const Primitive& prepare(std::size_t primitive);

private:
    const Model& model_;
    FoundationCover cover_;
    Primitive mesh_;
    std::vector<std::uint32_t> first_, next_;
};

// Merge generated static opaque roofs by material and 128 m X/Z cell. Vertices
// are baked into the runtime world frame (X east, Y up, Z south). No collision
// geometry, source transforms, or building detail metadata is modified.
BuildingBatches buildRoofBatches(const Model& model);
// Roofs and fixed entrances use opaque materials. Balcony railings can also
// use a cutout texture; the original material and vertex UVs are retained.
BuildingBatches buildFixedExteriorBatches(const Model& model);
// Simple static opaque walls only. Near-cell fallback uses the same group bounds
// as ModelVisibility, including alternative geometry and moving-panel padding.
BuildingBatches buildWallBatches(const Model& model, const ModelVisibility& visibility);

} // namespace viewer
