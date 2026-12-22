#include "water_layer.hpp"
#include "collision_world.hpp"
#include "file_fingerprint.hpp"
#include "glb_document.hpp"
#include "model_merge.hpp"
#include "tree_layer.hpp"
#include "water_barriers.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
using Json = nlohmann::json;

bool crossingPavement(const DrawInstance& draw) {
    return draw.terrainOverlay && (draw.name == "roads_asphalt" || draw.name == "roads_dirt" ||
                                   draw.name == "roads_gravel" || draw.name == "roads_paving_stones");
}

void fitBankTrees(const CollisionWorld& banks, TreeLayer& trees) {
    for (auto& tree : trees.instances) {
        auto& root = tree.transform[3];
        const auto bed = banks.groundAt(root.x, root.z, std::numeric_limits<float>::lowest(), root.y);
        if (!bed) continue;
        const float delta = bed->height - root.y;
        root.y = bed->height;
        tree.boundsMin.y += delta;
        tree.boundsMax.y += delta;
    }
}

void replaceTerrain(Model& town, Model& layer, std::vector<DrawInstance>::iterator patch,
                    const Json& removed, const Json& faceCount, TreeLayer* trees) {
    auto base = std::find_if(town.draws.begin(), town.draws.end(), [](const auto& draw) {
        return draw.name == "terrain";
    });
    if (base == town.draws.end() || base->transform != patch->transform)
        throw std::runtime_error("Water terrain frame mismatch");

    auto& original = town.primitives.at(base->primitive);
    const auto patchId = patch->primitive;
    const auto& replacement = layer.primitives.at(patchId);
    const auto count = original.indices.size() / 3;
    if (!faceCount.is_number_unsigned() || faceCount != count || removed.size() > count ||
        original.vertices.size() + replacement.vertices.size() > std::numeric_limits<std::uint32_t>::max())
        throw std::runtime_error("Water terrain topology mismatch");

    // Validate all removals before modifying the town. Retain the original
    // material, UV frame and draw identity for terrain rendering and physics.
    std::vector<std::uint32_t> indices;
    indices.reserve((count - removed.size()) * 3 + replacement.indices.size());
    const bool barriers = std::any_of(town.draws.begin(), town.draws.end(), isMappedBarrier);
    Primitive removedGround;
    std::size_t next = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto first = original.indices.begin() + 3 * i;
        if (next < removed.size() && removed[next].is_number_unsigned() && removed[next] == i) {
            if (barriers) {
                for (auto it = first; it != first + 3; ++it) {
                    removedGround.indices.push_back(static_cast<std::uint32_t>(removedGround.vertices.size()));
                    removedGround.vertices.push_back(original.vertices.at(*it));
                }
            }
            ++next;
            continue;
        }
        indices.insert(indices.end(), first, first + 3);
    }
    if (next != removed.size()) throw std::runtime_error("Invalid water terrain face order or index");
    const auto offset = static_cast<std::uint32_t>(original.vertices.size());
    // The second index of a generated NW-SW-SE triangle is the row stride.
    // Save it before a cut can remove that very first triangle.
    town.terrainPatch = Model::TerrainPatch{base->primitive, offset, original.indices[1]};
    for (const auto index : replacement.indices) indices.push_back(offset + index);
    original.vertices.insert(original.vertices.end(), replacement.vertices.begin(), replacement.vertices.end());
    original.indices.swap(indices);
    town.boundsMin = glm::min(town.boundsMin, layer.boundsMin);
    town.boundsMax = glm::max(town.boundsMax, layer.boundsMax);

    if (barriers || (trees && !trees->instances.empty())) {
        Model ground;
        ground.primitives.push_back(std::move(layer.primitives[patchId]));
        ground.draws.push_back({0, patch->transform, "terrain"});
        const CollisionWorld banks(ground);
        if (trees) fitBankTrees(banks, *trees);
        if (barriers) fitWaterBarriers(town, banks, layer, std::move(removedGround), base->transform);
    }
    layer.draws.erase(patch);
    layer.primitives.erase(layer.primitives.begin() + patchId);
    for (auto& draw : layer.draws) if (draw.primitive > patchId) --draw.primitive;
}
}

void applyWaterLayer(Model& town, const std::filesystem::path& path, const std::filesystem::path& map,
                     TreeLayer* trees) {
    const auto document = readGlbDocument(path);
    const auto& metadata = document.at("scenes").at(document.value("scene", 0)).at("extras");
    const auto& version = metadata.at("version");
    if (metadata.at("schema") != "godollo.water" || !version.is_number_integer() ||
        (version != 1 && version != 2 && version != 3) || metadata.at("map_sha256") != fileSha256(map))
        throw std::runtime_error("Water companion does not match the map or schema: " + path.string());
    if (!document.value("skins", Json::array()).empty() || !document.value("animations", Json::array()).empty())
        throw std::runtime_error("Water companion must be static");
    for (const char* key : {"buffers", "images"})
        for (const auto& entry : document.value(key, Json::array()))
            if (entry.contains("uri")) throw std::runtime_error("Water companion must be self-contained");

    const auto& removed = metadata.at("remove_faces");
    if (!removed.is_array()) throw std::runtime_error("Invalid water terrain removals");
    if (document.at("meshes").empty()) {
        if (!removed.empty()) throw std::runtime_error("Missing water terrain replacement");
        return;
    }
    Model layer = loadModel(path);
    auto patch = layer.draws.end();
    for (auto it = layer.draws.begin(); it != layer.draws.end(); ++it) {
        if (it->name == "water_terrain_patch" && patch == layer.draws.end()) patch = it;
        else if (version == 3 && it->fence && it->name.rfind("bridge_handrails_", 0) == 0) {
            const auto& rail = layer.materials.at(layer.primitives.at(it->primitive).material);
            if (rail.alphaMode != "MASK" || !rail.doubleSided || rail.baseColorTexture < 0)
                throw std::runtime_error("Bridge handrails require a double-sided textured mask");
        } else if (it->name.rfind("water_surface_", 0) != 0 && it->name.rfind("bridge_slab_", 0) != 0 &&
                   !(version >= 2 && crossingPavement(*it)))
            throw std::runtime_error("Unexpected water companion geometry");
    }
    if ((patch == layer.draws.end()) != removed.empty())
        throw std::runtime_error("Water terrain cut and replacement disagree");
    if (patch != layer.draws.end()) {
        if (std::count_if(layer.draws.begin(), layer.draws.end(), [&](const auto& draw) {
                return draw.primitive == patch->primitive;
            }) != 1) throw std::runtime_error("Water terrain patch must have a unique primitive");
        replaceTerrain(town, layer, patch, removed, metadata.at("terrain_face_count"), trees);
    }
    const auto originalDraws = town.draws.size();
    appendStaticModel(town, std::move(layer));
    if (version >= 2) {
        const auto firstPatch = town.draws.begin() + originalDraws;
        for (auto it = firstPatch; it != town.draws.end(); ++it) {
            if (!crossingPavement(*it)) continue;
            const auto road = std::find_if(town.draws.begin(), firstPatch, [&](const auto& draw) {
                return draw.name == it->name;
            });
            if (road != firstPatch)
                town.primitives.at(it->primitive).material = town.primitives.at(road->primitive).material;
        }
    }
}
} // namespace viewer
