#pragma once
#include "model.hpp"

namespace viewer {
struct TreeAsset;
enum class Crop : unsigned;
enum class Plant { None, Broadleaf, Pine, Wood, Shrub, Forest, Maize, Sunflower, Wheat, Reed, Hedge };

// Side textures run from tips at the first row to roots at the last.
// Repeating canopies have no vertical gradient.
struct PlantPaint {
    Plant plant = Plant::None;
    bool canopy = false;
};
PlantPaint cropPaint(Crop crop, bool canopy);
PlantPaint vegetationPaint(const TreeAsset& asset);

// Render-only sRGB copy for KTX baking or a one-time uncompressed upload.
// Coverage, card fitting, colour matching and gameplay use the source pixels.
ImageData paintedVegetation(const ImageData& source, PlantPaint paint);
} // namespace viewer
