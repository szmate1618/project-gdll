#pragma once
#include "map_source.hpp"

#include "forest_geometry.hpp"
#include "scrub_clumps.hpp"
#include "visibility.hpp"
#include <array>
#include <filesystem>
#include <set>

namespace viewer {

enum class Crop : unsigned { Maize, Sunflower, Wheat, Reedbed, Hedge, Scrub, Count };
inline constexpr std::size_t cropCount = static_cast<std::size_t>(Crop::Count);
inline constexpr std::array<const char*, cropCount> cropNames{"maize", "sunflower", "wheat", "reedbed", "hedge", "scrub"};
inline constexpr double cropCellMeters = 8.0;
inline constexpr float cropRowRadius = 12.f;
inline constexpr double wheatRowSpacing = .46;
inline constexpr float cropTileMeters = 7.2f;
inline constexpr float wheatRowRadius = 21.f;
// Include the metre-snapped eye's half diagonal and the bow of a wheat strip.
inline constexpr float wheatRowPadding = 1.f;
constexpr bool hasCropRows(Crop crop) {
    return crop == Crop::Maize || crop == Crop::Sunflower || crop == Crop::Wheat || crop == Crop::Reedbed;
}
struct CropRange { std::size_t first = 0, count = 0; };
struct CropCell {
    glm::ivec2 grid; // East/north in 8 m steps
    bool full = false;
    ForestPolygon footprint;
    std::array<CropRange, 2> volume; // canopy and exterior sides
};
// Validated map placements shared by rendering, sight and movement noise.
// Only the side masks (the shrub atlas for scrub) affect perception.
struct CropField {
    Crop crop{};
    glm::dvec2 axis{1, 0};
    std::vector<CropCell> cells;
    std::vector<ScrubPlant> shrubs;
};
// A reversed edge in the same field means a tile seam, not an outer wall.
using CropEdges = std::set<std::array<float,4>>;
CropEdges cropEdges(const CropField& field);
float hedgeU(glm::vec3 a, glm::vec3 b, glm::vec3 position);
struct CropLayout {
    ForestGround ground;
    std::vector<CropField> fields;
    std::array<std::filesystem::path, cropCount> masks;
};
CropLayout loadCropLayout(const MapSource& map, const std::filesystem::path& textures,
                          const Model& scene);

struct CropBlock {
    Crop crop{};
    glm::dvec2 axis{1, 0}; // Row direction in east/north metres
    VisibilityBounds bounds;
    std::vector<CropCell> cells;
    std::array<CropRange, 2> volume; // Scrub has opaque clumps and the original cutout cards.
    CropRange looseCards; // Same three axes, excluding bushes replaced by the clumps.
    std::size_t clumps = 0;
};
struct CropLayer {
    std::vector<CropBlock> blocks;
    VisibilityIndex index;
    ForestGround ground;
    Model columns; // Two primitives per crop, released after static upload.
    // Per-vertex bend centre (XYZ) and metres above the root (W). Only
    // irregular scrub needs this stream. Rows and walls have known heights.
    std::array<std::vector<glm::vec4>,2> scrubAnchors;
};

struct PreparedVegetation;
// With an upload destination, prepared images have dimensions but no RGBA pixels.
CropLayer prepareCropLayer(CropLayout layout, bool prepareClumps, PreparedVegetation* prepared);
CropLayer loadCropLayer(const std::filesystem::path& map, const std::filesystem::path& textures,
                        const Model& scene, bool prepareClumps = false, PreparedVegetation* prepared = nullptr);
struct ScrubDraw { CropRange cards, clumps; };
ScrubDraw selectScrub(const CropBlock& block, glm::vec3 eye, bool useClumps);

// Instance endpoints are world XYZ with a continuous texture coordinate along the row.
// The third vector holds midpoint elevation, height, brightness and lateral bow.
struct CropStrip {
    glm::vec4 from, to, shape;
    float fadeEnd = 0; // Horizontal metres. Zero keeps a full-height strip.
};
using CropRows = std::array<std::vector<CropStrip>, cropCount>;
// Camera-independent placement. Only the small set of cells under the
// current opening needs to keep these sampled elevations in memory.
struct CropPlanting {
    Crop crop{};
    struct Row { CropStrip strip; int row; double offset; };
    struct Edge { CropStrip strip; glm::ivec2 neighbour; };
    std::vector<Row> plants;
    std::vector<Edge> edges;
};
bool cropDetail(glm::ivec2 grid, glm::vec2 eye);
bool cropRowsInRange(Crop crop, glm::ivec2 grid, glm::vec2 eye);
CropPlanting plantCropRows(const CropCell& cell, Crop crop, glm::dvec2 axis, const ForestGround& ground);
CropPlanting plantCropCell(const CropCell& cell, const CropBlock& block, const ForestGround& ground);
void appendCropRows(const CropPlanting& planting, const CropBlock& block, glm::vec2 eye,
                    bool interior, std::vector<CropStrip>& strips);
float cropHeight(Crop crop);
float cropCanopy(Crop crop);
} // namespace viewer
