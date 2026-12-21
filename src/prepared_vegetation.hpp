#pragma once
#include "tree_card_split.hpp"
#include "tree_layer.hpp"

namespace viewer {
struct PreparedImage {
    std::filesystem::path source, ktx;
    std::string digest;
    int width = 0, height = 0;
};
struct PreparedVegetation {
    std::vector<PreparedImage> images;
    std::vector<std::optional<glm::vec3>> means; // Visible linear color per material.
    std::vector<Primitive> geometry;
    std::vector<TreeCardRanges> cards;
};

// The source asset remains authoritative for placement, collision and identity.
TreeAsset loadVegetationAsset(const std::string& id, const std::filesystem::path& path,
                             bool usePrepared, bool matchCanopy = true);
ImageData loadVegetationTexture(const std::filesystem::path& path);
void prepareVegetationGeometry(const TreeAsset& asset, PreparedVegetation& result);
void writeVegetationMetadata(const TreeAsset& asset, const std::filesystem::path& directory,
                             const std::string& sourceDigest);
} // namespace viewer
