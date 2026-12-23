#pragma once
#include "map_source.hpp"
#include "model.hpp"

namespace viewer {
// Load a standalone binary scene or a source GLB with an optional prepared
// sibling. Other assets keep the general model loader.
Model loadSceneMap(MapSource& source, bool requireSelfContained = false);
// Write and verify a new staging file. The caller publishes it atomically.
void bakeSceneMap(const std::filesystem::path& input, const std::filesystem::path& output);
void validateSelfContainedGlb(const std::filesystem::path& path);
} // namespace viewer
