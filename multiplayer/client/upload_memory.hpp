#pragma once

#include "scene.hpp"
#include "scene_upload_memory.hpp"

namespace multiplayer {
inline void releaseClientUploadMemory(Scene& scene) {
    viewer::releaseSceneUploadMemory(scene.model, scene.trees ? &*scene.trees : nullptr, &scene.zombies,
                                     scene.forests ? &*scene.forests : nullptr, &scene.dogs);
}
} // namespace multiplayer
