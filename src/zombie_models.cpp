#include "zombie_models.hpp"
#include "affine_transform.hpp"
#include "zombie_animation_cache.hpp"
#include "zombie_lod.hpp"
#include "zombie_paint.hpp"
#include "zombie_placement.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>

namespace viewer {
namespace {
bool modelFile(const std::filesystem::path& path) {
    const auto extension = path.extension();
    return std::filesystem::is_regular_file(path) && (extension == ".glb" || extension == ".gltf");
}
} // namespace

bool hasZombieModels(const std::filesystem::path& source) {
    if (std::filesystem::is_directory(source)) {
        for (const auto& entry : std::filesystem::directory_iterator(source))
            if (modelFile(entry.path())) return true;
        return false;
    }
    return modelFile(source);
}

ZombieLayer loadZombieLayer(const std::filesystem::path& source,
                           const CollisionWorld& world, const Model& scene,
                           glm::vec2 center, std::size_t count, float radius,
                           const std::vector<glm::vec2>& boundary, std::size_t dormant) {
    if (count == 0) return {};
    const auto placements = boundary.empty() ? placeZombies(world, scene, center, count, radius) :
        placeZombiesInRegion(world, scene, boundary, count);
    return loadZombieLayer(source, placements, false, dormant);
}

ZombieLayer loadZombieLayer(const std::filesystem::path& source,
                           const std::vector<glm::mat4>& placements, bool replica, std::size_t dormant) {
    if (placements.empty() && !dormant) return {};
    ZombieModelLoad models(zombieModelFiles(source), placements.size() + dormant, false);
    return models.place(placements, replica, dormant);
}

std::vector<std::filesystem::path> zombieModelFiles(const std::filesystem::path& source) {
    std::vector<std::filesystem::path> files;
    if (std::filesystem::is_directory(source)) {
        for (const auto& entry : std::filesystem::directory_iterator(source)) {
            if (modelFile(entry.path())) files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
    } else if (std::filesystem::is_regular_file(source)) files.push_back(source);
    if (files.empty()) throw std::runtime_error("No zombie GLB/glTF files found in " + source.string());
    return files;
}

ZombieModelLoad::ZombieModelLoad(std::vector<std::filesystem::path> files, std::size_t slots, bool background)
    : slots_(slots), paths_(std::move(files)) {
    if (!slots) return;
    if (paths_.empty()) throw std::runtime_error("Missing zombie character models");
    const auto used = std::min(paths_.size(), slots);
    // Reserve capacity for scene construction and the window thread. Each
    // batch owns its paths, even when a sibling fails during construction.
    const auto cores = std::thread::hardware_concurrency();
    const auto limit = background ? std::clamp(cores / 2, 1u, 4u) : 1u;
    const auto batch = (used + limit - 1) / limit;
    const auto policy = background ? std::launch::async | std::launch::deferred : std::launch::deferred;
    for (std::size_t i = 0; i < used; i += batch) {
        const auto end = std::min(i + batch, used);
        std::vector<std::filesystem::path> group(paths_.begin() + i, paths_.begin() + end);
        batches_.push_back(std::async(policy, [group = std::move(group)] {
            std::vector<Variant> variants;
            variants.reserve(group.size());
            for (const auto& path : group) {
                auto& v = variants.emplace_back();
                v.base = loadRuntimeZombieModel(path, ZombieMeshKind::base);
                v.parts = loadZombieDismemberment(path, v.base);
                v.capsules = loadZombieHitCapsules(path, v.base);
                v.lods = loadZombieLods(path, v.base, [](const std::filesystem::path& lod) {
                    return loadRuntimeZombieModel(lod, ZombieMeshKind::lod);
                });
                applyZombiePaint(path, v.base, v.lods, v.parts.meshes);
            }
            return variants;
        }));
    }
}

ZombieLayer ZombieModelLoad::place(const std::vector<glm::mat4>& placements, bool replica, std::size_t dormant) {
    ZombieLayer result;
    const auto count = placements.size() + dormant;
    if (count != slots_) throw std::runtime_error("Zombie model count does not match population");
    if (!count) return result;
    std::vector<glm::mat4> normalization;
    for (auto& batch : batches_) for (auto& variant : batch.get()) {
        const auto& path = paths_[result.assets.size()];
        auto& asset = variant.base;
        result.dismembermentAssets.push_back(std::move(variant.parts));
        result.capsuleAssets.push_back(std::move(variant.capsules));
        const auto low = asset.model.boundsMin, high = asset.model.boundsMax;
        const float height = high.y - low.y;
        if (!std::isfinite(height) || height <= 0)
            throw std::runtime_error("Zombie asset has no positive height: " + path.string());
        const float scale = 1.8f / height;
        const auto origin = glm::vec3((low.x + high.x) * .5f, low.y, (low.z + high.z) * .5f);
        normalization.push_back(glm::translate(glm::scale(glm::mat4(1), glm::vec3(scale)), -origin));
        std::cout << "Zombie asset: " << path.filename() << "; idle clip " << asset.clipName
                  << ", " << asset.duration << " s, " << asset.frameCount << " samples\n";
        for (const auto* clip : {asset.walkClip ? &*asset.walkClip : nullptr, asset.runClip ? &*asset.runClip : nullptr})
            if (clip) std::cout << "  Locomotion: " << clip->name << ", " << clip->duration
                               << " s, " << clip->frameCount << " samples\n";
        for (const auto& warning : asset.model.warnings)
            std::cerr << "Zombie asset warning: " << warning << '\n';
        result.lodAssets.push_back(std::move(variant.lods));
        if (asset.preparedAnimation) std::cout << "  Using prepared zombie animation\n";
        std::cout << "  Reduced mesh levels: " << result.lodAssets.back().size() << '\n';
        result.assets.push_back(std::move(asset));
    }
    result.boundsMin = glm::vec3(std::numeric_limits<float>::max());
    result.boundsMax = glm::vec3(std::numeric_limits<float>::lowest());
    result.instances.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto asset = i % result.assets.size();
        const auto restRoot = i < placements.size() ? placements[i] : glm::mat4(1);
        const auto transform = affineProduct(restRoot, normalization[asset]);
        const float phase = static_cast<float>(std::fmod(static_cast<double>(i) * 0.61803398875, 1.0));
        ZombieInstance instance;
        instance.asset = asset;
        instance.transform = transform;
        instance.restTransform = transform;
        instance.restRoot = restRoot;
        instance.phase = phase;
        instance.removed = replica || i >= placements.size();
        result.instances.push_back(std::move(instance));
        if (i >= placements.size()) continue;
        const auto& model = result.assets[asset].model;
        for (int corner = 0; corner < 8; ++corner) {
            const glm::vec3 p(corner & 1 ? model.boundsMax.x : model.boundsMin.x,
                              corner & 2 ? model.boundsMax.y : model.boundsMin.y,
                              corner & 4 ? model.boundsMax.z : model.boundsMin.z);
            const glm::vec3 worldPoint(transform * glm::vec4(p, 1));
            result.boundsMin = glm::min(result.boundsMin, worldPoint);
            result.boundsMax = glm::max(result.boundsMax, worldPoint);
        }
    }
    if (replica) result.invalidateRenderData();
    else result.rebuildSpatialIndex();
    return result;
}

} // namespace viewer
