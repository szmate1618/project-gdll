#pragma once

#include "scene.hpp"
#include "building_geometry.hpp"
#include "zombie_dismemberment.hpp"

#ifdef __GLIBC__
#include <malloc.h>
#endif

namespace multiplayer {
// Call once on the graphical replica after the renderer has built all tree
// cards, forest batches and actor variants. Keep the scene and item images
// available for runtime consumers, including changes to graphics settings.
inline void releaseClientUploadMemory(Scene& scene) {
    const auto releasePixels = [](viewer::Model& model) {
        for (auto& image : model.images)
            std::vector<std::uint8_t>().swap(image.rgba);
    };
    if (scene.trees)
        for (auto& tree : scene.trees->assets) releasePixels(tree.model);
    if (scene.forests) releasePixels(scene.forests->volumes);

    const auto releaseActors = [&](auto& layer) {
        for (auto& asset : layer.assets) releasePixels(asset.model);
        for (auto& levels : layer.lodAssets)
            for (auto& level : levels) releasePixels(level.model);
    };
    releaseActors(scene.zombies);
    releaseActors(scene.dogs);
    for (auto& parts : scene.zombies.dismembermentAssets)
        for (auto& mesh : parts.meshes) {
            releasePixels(mesh.model);
            viewer::compactSeveredMesh(mesh);
        }

#ifdef __GLIBC__
    // Return the upload scratch pages before allocating the compact arrays.
    malloc_trim(0);
#endif
    viewer::compactBuildingGeometry(scene.model);
#ifdef __GLIBC__
    // The original building buffers can now be returned before gameplay.
    malloc_trim(0);
#endif
}
} // namespace multiplayer
