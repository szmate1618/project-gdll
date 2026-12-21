#include "building_geometry.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <limits>
#include <map>
#include <string_view>

namespace viewer {
namespace {
// Keep small allocations together, away from the upload arrays being freed.
// The deque keeps references stable as we add meshes to the same arena.
struct BuildingStorage {
    std::pmr::monotonic_buffer_resource arena;
    std::pmr::deque<BuildingGeometry> meshes{&arena};
};

void storeWallNormals(BuildingGeometry& geometry, const Primitive& mesh) {
    // Glazed openings split a flat wall into many pieces. Share exact float
    // bit patterns, including signed zero, without recomputing the normals.
    std::map<std::array<std::uint32_t, 3>, std::uint16_t> palette;
    geometry.normalIds.reserve(mesh.vertices.size());
    for (const auto& vertex : mesh.vertices) {
        const auto bits = glm::floatBitsToUint(vertex.normal);
        const auto entry = palette.try_emplace({bits.x, bits.y, bits.z}, geometry.wallNormals.size());
        if (entry.second) geometry.wallNormals.push_back(vertex.normal);
        geometry.normalIds.push_back(entry.first->second);
    }
}

bool buildingMesh(std::string_view name) {
    if (name.rfind("building_", 0) != 0) return false;
    // Both the plain shell and the close-up alternative end in "_walls".
    for (const std::string_view suffix : {"_walls", "_roof", "_windows", "_doors"})
        if (name.size() >= suffix.size() && name.substr(name.size() - suffix.size()) == suffix) return true;
    return false;
}
} // namespace

void compactBuildingGeometry(Model& model) {
    std::vector<unsigned> users(model.primitives.size());
    for (const auto& draw : model.draws) ++users.at(draw.primitive);
    auto storage = std::make_shared<BuildingStorage>();
    for (const auto& draw : model.draws) {
        if (users[draw.primitive] != 1 || !buildingMesh(draw.name)) continue;
        auto& mesh = model.primitives[draw.primitive];
        if (mesh.indices.empty() || mesh.indices.size() % 3 != 0) continue;
        // Both the vertex and normal tables must fit 16-bit indices.
        constexpr std::size_t maxVertices = std::numeric_limits<std::uint16_t>::max() + 1u;
        if (mesh.vertices.size() > maxVertices ||
            *std::max_element(mesh.indices.begin(), mesh.indices.end()) >= mesh.vertices.size()) continue;

        auto& geometry = storage->meshes.emplace_back(&storage->arena);
        geometry.positions.reserve(mesh.vertices.size());
        for (const auto& v : mesh.vertices) geometry.positions.push_back(v.position);
        if (mesh.material >= 0 && model.materials.at(mesh.material).wallFinish != WallFinish::None)
            storeWallNormals(geometry, mesh);
        geometry.indices.assign(mesh.indices.begin(), mesh.indices.end());
        mesh.buildingGeometry = std::shared_ptr<const BuildingGeometry>(storage, &geometry);
        std::vector<Vertex>().swap(mesh.vertices);
        std::vector<std::uint32_t>().swap(mesh.indices);
    }
}
} // namespace viewer
