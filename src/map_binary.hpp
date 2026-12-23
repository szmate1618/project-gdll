#pragma once
#include "model.hpp"
#include <string_view>
#include <tiny_gltf.h>

namespace viewer {
// Authored layouts need the original local coordinates and node
// transform so the regular floorplan reader can validate them on both paths.
struct MapFloorplan {
    std::string building;
    glm::mat4 transform;
    tinygltf::Value metadata;
};
Model convertMapForBake(const std::filesystem::path& path, std::string_view bytes,
                        std::vector<MapFloorplan>& plans);
std::string encodeMap(const Model& model, const std::vector<MapFloorplan>& plans);
Model decodeMap(std::string_view data);
} // namespace viewer
