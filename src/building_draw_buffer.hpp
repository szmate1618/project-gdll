#pragma once

#include "model.hpp"

namespace viewer {

struct BuildingDrawRange {
    std::size_t page, material, firstIndex;
    int count;
    bool packedSolid; // Vertex RGB holds color, alpha holds the double-sided flag.
};

// Cells remain separate visibility units. Each range addresses world-space
// vertices and rebased indices shared by the fixed exteriors and distant walls.
struct BuildingDrawBuffer {
    // Solid pages carry the base solid material as a layout marker. Other
    // pages use -1. The range selects the actual material for every draw.
    std::vector<Primitive> pages;
    std::vector<Material> materials;
    std::vector<BuildingDrawRange> fixedExteriors, walls, poles;
    std::vector<std::size_t> poleSources;
};

BuildingDrawBuffer packBuildingDraws(const Model& scene, std::vector<Primitive> fixedExteriors, std::vector<Primitive> walls,
                                     const std::vector<Material>& materials, const Material& fallback);

} // namespace viewer
