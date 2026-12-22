#pragma once

#include "building_geometry.hpp"
#include "dog_layer.hpp"
#include "forest_layer.hpp"
#include "tree_layer.hpp"
#include "zombie_dismemberment.hpp"
#include "zombie_layer.hpp"

#ifdef __GLIBC__
#include <malloc.h>
#endif

namespace viewer {
// Call once with the layers passed to the OpenGL renderer, after tree cards,
// forest batches, actor variants and all scene uploads are complete. Runtime
// graphics settings still need the scene images and compact wall geometry.
inline void releaseSceneUploadMemory(Model& scene, TreeLayer* trees = nullptr, ZombieLayer* zombies = nullptr,
                                     ForestLayer* forests = nullptr, DogLayer* dogs = nullptr) {
    const auto releasePixels = [](Model& model) {
        for (auto& image : model.images)
            std::vector<std::uint8_t>().swap(image.rgba);
    };
    if (trees)
        for (auto& tree : trees->assets) releasePixels(tree.model);
    if (forests) releasePixels(forests->volumes);

    const auto releaseActors = [&](auto& layer) {
        layer.releaseAnimationVertices();
        for (auto& asset : layer.assets) releasePixels(asset.model);
        for (auto& levels : layer.lodAssets)
            for (auto& level : levels) releasePixels(level.model);
    };
    if (dogs) releaseActors(*dogs);
    if (zombies) {
        releaseActors(*zombies);
        for (auto& parts : zombies->dismembermentAssets)
            for (auto& mesh : parts.meshes) {
                releasePixels(mesh.model);
                compactSeveredMesh(mesh);
            }
    }

#ifdef __GLIBC__
    // Return the upload scratch pages before allocating the compact arrays.
    malloc_trim(0);
#endif
    compactBuildingGeometry(scene);
#ifdef __GLIBC__
    // The original building buffers can now be returned before gameplay.
    malloc_trim(0);
#endif
}
} // namespace viewer
