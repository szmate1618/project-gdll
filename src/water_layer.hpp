#pragma once
#include "map_source.hpp"
#include "model.hpp"

namespace viewer {
struct TreeLayer;
// Apply a fingerprinted companion to the base town before building any spatial
// indexes. The original ground faces are replaced in both rendering and physics.
void applyWaterLayer(Model& town, const std::filesystem::path& path, const MapSource& map,
                     TreeLayer* trees = nullptr);
}
