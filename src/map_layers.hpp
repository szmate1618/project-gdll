#pragma once
#include <glm/vec2.hpp>
#include <vector>

namespace viewer {
struct Model;
struct ForestLayer;
struct CropLayout;

// Runtime X/Z metres. Each group of boundary edges defines one even-odd
// fill, including any holes. Disjoint fields can overlap independently.
struct MapEdge { glm::vec2 a, b; };
using MapBoundary = std::vector<MapEdge>;
struct MapLayers {
    std::vector<MapBoundary> forest, vegetation, water;
    MapBoundary fences;
    std::vector<glm::vec2> openings; // Candidate midpoints, narrowest gaps first.
};
MapLayers prepareMapLayers(const Model& model, const ForestLayer* forest, const CropLayout* crops);
}
