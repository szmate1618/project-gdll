#pragma once
#include "map_source.hpp"
#include "forest_geometry.hpp"
#include "tree_layer.hpp"
#include "vegetation_palette.hpp"
#include "visibility.hpp"

namespace viewer {
class CollisionWorld;
// Both crop rows and trees must use the published terrain, even under a road.
ForestGround vegetationGround(const Model& scene);
// Called after placement, with detected and generated trees in their final order.
void installTreeTrunks(CollisionWorld& world, const TreeLayer& trees);
// Standalone gameplay also needs the exact source alpha for sight queries.
void setForestShrubCover(CollisionWorld& world, TreeLayer& trees);

struct ForestPatch {
    std::string id;
    VisibilityBounds bounds;
    std::size_t firstTree = 0, treeCount = 0; // Indices in combined TreeLayer.
    std::size_t firstDraw = 0, drawCount = 0; // Indices in volumes.draws.
    std::vector<std::size_t> detectedTrees; // Existing trees within this footprint.
    ForestPolygon footprint{}; // Full source footprint, including clearing holes.
    // Placement also clips to the source footprint. Rendering membership uses
    // this old region alone; see docs/FORESTS.md's visibility/authoring contract.
    ForestPolygon oldForest{};
};
struct ForestLayer {
    // Volume material order: side walls, then the horizontal canopy.
    static constexpr std::size_t canopyMaterialIndex = 1;
    Model volumes;
    std::vector<ForestPatch> patches;
    float detailDistance = 350;
    std::shared_ptr<const PreparedVegetation> prepared{};
    // Loaded forest atlases carry their palette into the uncompressed upload.
    // In-memory volumes already have their intended colours, like tree cards.
    PlantPaint volumePaint{};
};
// Validates map identity/frame, creates all placements once and appends them to
// the shared tree layer. An error leaves the supplied trees unchanged.
ForestLayer loadForestLayer(const std::filesystem::path& config,
    const MapSource& map, const Model& scene,
    const CollisionWorld& placementWorld, TreeLayer& trees, bool usePrepared = false,
    const ForestGround& sharedGround = {});
bool forestUsesTrees(const ForestPatch& patch, glm::vec3 eye,
    bool scoped, float detailDistance);
} // namespace viewer
