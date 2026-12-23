#pragma once
#include "tree_layer.hpp"
#include <optional>

namespace viewer {
// Role-independent placements only. Load the actual assets, check their
// current digests and compute bounds when the session role is known.
struct TreeManifest {
    struct Asset {
        std::string id;
        std::filesystem::path path;
        std::string digest;
    };
    struct Bounds { glm::dvec3 minimum, maximum; };
    std::filesystem::path source;
    std::string digest; // Exact JSON bytes when staging across a menu visit.
    std::vector<Asset> assets;
    std::vector<TreeInstance> instances;
    std::vector<std::optional<Bounds>> declaredBounds;
};

TreeManifest parseTreeManifest(const std::filesystem::path& manifest, const MapSource& map, bool fingerprint = false);
TreeLayer buildTreeLayer(TreeManifest manifest, bool usePrepared);
} // namespace viewer
