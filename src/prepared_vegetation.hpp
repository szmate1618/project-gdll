#pragma once
#include "tree_card_split.hpp"
#include "tree_layer.hpp"

namespace viewer {
// The same PNG can supply both a full-size forest and a tinted scrub canopy.
enum class VegetationTexture { Original, CropSide, CropTop, ScrubTop };
VegetationTexture vegetationTextureKind(const TreeAsset& asset);
glm::ivec2 vegetationTextureSize(const std::filesystem::path& path, VegetationTexture kind);
ImageData loadVegetationTexture(const std::filesystem::path& path,
                                VegetationTexture kind = VegetationTexture::Original);

struct PreparedImage {
    std::filesystem::path source, ktx;
    std::string digest;
    int width = 0, height = 0;
    VegetationTexture kind = VegetationTexture::Original;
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
void prepareVegetationGeometry(const TreeAsset& asset, PreparedVegetation& result);
void writeVegetationMetadata(const TreeAsset& asset, const std::filesystem::path& directory,
                             const std::string& sourceDigest);
} // namespace viewer
