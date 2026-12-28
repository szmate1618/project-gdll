#include "building_draw_buffer.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace viewer {
BuildingDrawBuffer packBuildingDraws(const Model& scene, std::vector<Primitive> fixedExteriors, std::vector<Primitive> walls,
                                     const std::vector<Material>& materials, const Material& fallback) {
    BuildingDrawBuffer result;
    // Pole meshes already represent independent world-space cells. Keep
    // their original visibility, material and source order in every pass.
    std::vector<Primitive> poles;
    for (std::size_t i = 0; i < scene.draws.size(); ++i) {
        const auto& draw = scene.draws[i];
        if (draw.name.rfind("poles_", 0) != 0 || draw.transform != glm::mat4(1) ||
            draw.horizontalMotionRadius != 0 || draw.detailDistance != 0 || draw.fence) continue;
        const auto& mesh = scene.primitives.at(draw.primitive);
        if (mesh.material < 0 || mesh.indices.empty()) continue;
        const auto& material = materials.at(mesh.material);
        if (material.alphaMode != "OPAQUE" || material.wallFinish != WallFinish::None) continue;
        poles.push_back(mesh);
        result.poleSources.push_back(i);
    }
    if (fixedExteriors.empty() && walls.empty() && poles.empty()) return result;
    result.materials = materials;
    const auto fallbackId = result.materials.size();
    result.materials.push_back(fallback);
    const auto solidBase = result.materials.size();
    for (bool unlit : {false, true}) {
        auto& solid = result.materials.emplace_back();
        solid.unlit = unlit;
        solid.doubleSided = true;
    }

    // Keep solids separate so a single textured railing cannot force all
    // merged walls to carry UVs. Ranges stay in their original draw order.
    constexpr auto unused = std::numeric_limits<std::size_t>::max();
    std::size_t active[2] = {unused, unused};
    const auto pack = [&](std::vector<Primitive>& cells, std::vector<BuildingDrawRange>& ranges, bool solids) {
        constexpr std::size_t maxVertices = std::numeric_limits<std::uint32_t>::max();
        constexpr std::size_t maxIndices = std::numeric_limits<int>::max();
        ranges.reserve(cells.size());
        for (auto& cell : cells) {
            if (cell.vertices.size() > maxVertices || cell.indices.size() > maxIndices)
                throw std::length_error("Building cell exceeds OpenGL index limits");
            auto material = cell.material < 0 ? fallbackId : static_cast<std::size_t>(cell.material);
            const auto& source = cell.material < 0 ? fallback : materials.at(material);
            // Opaque surfaces ignore alpha. Carry sidedness there so alternating
            // walls and roofs can share a draw without reordering depth ties.
            // A white material already carries the complete per-building
            // palette in RGB. Preserve it when combining roofs and walls.
            const bool vertexPalette = source.baseColor == glm::vec4(1);
            const bool packedSolid = solids && source.alphaMode == "OPAQUE" && source.baseColorTexture < 0 &&
                (vertexPalette || std::all_of(cell.vertices.begin(), cell.vertices.end(),
                            [](const Vertex& v) { return v.color == glm::vec4(1); }));
            if (packedSolid) {
                for (auto& vertex : cell.vertices) {
                    if (!vertexPalette) vertex.color = source.baseColor;
                    vertex.color.a = source.doubleSided ? 1.f : 0.f;
                }
                material = solidBase + source.unlit;
            }
            auto& slot = active[packedSolid];
            if (slot == unused || result.pages[slot].vertices.size() > maxVertices - cell.vertices.size() ||
                result.pages[slot].indices.size() > maxIndices - cell.indices.size()) {
                slot = result.pages.size();
                auto& page = result.pages.emplace_back();
                if (packedSolid) page.material = static_cast<int>(solidBase);
            }
            auto& page = result.pages[slot];
            ranges.push_back({slot, material, page.indices.size(),
                              static_cast<int>(cell.indices.size()), packedSolid});
            const auto base = static_cast<std::uint32_t>(page.vertices.size());
            for (const auto index : cell.indices) page.indices.push_back(base + index);
            page.vertices.insert(page.vertices.end(), cell.vertices.begin(), cell.vertices.end());
            cell = {}; // Release the consumed cell's storage during map loading.
        }
    };
    pack(fixedExteriors, result.fixedExteriors, true);
    pack(walls, result.walls, true);
    pack(poles, result.poles, false);
    return result;
}
} // namespace viewer
