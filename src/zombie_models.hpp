#pragma once
#include "zombie_layer.hpp"
#include <future>

namespace viewer {
std::vector<std::filesystem::path> zombieModelFiles(const std::filesystem::path& source);

// One population's model files. Loading needs no world, player, or OpenGL
// state. Placement consumes the results in filename order, regardless of
// which worker finished first.
class ZombieModelLoad {
public:
    ZombieModelLoad(std::vector<std::filesystem::path> files, std::size_t slots, bool background);
    // Includes unused variants, which still belong to the network content fingerprint.
    const std::vector<std::filesystem::path>& files() const { return paths_; }
    ZombieLayer place(const std::vector<glm::mat4>& placements, bool replica, std::size_t dormant);
private:
    struct Variant {
        AnimatedModel base;
        ZombieDismembermentAsset parts;
        ZombieCapsuleAsset capsules;
        std::vector<AnimatedModel> lods;
    };
    std::size_t slots_;
    std::vector<std::filesystem::path> paths_;
    std::vector<std::future<std::vector<Variant>>> batches_;
};
} // namespace viewer
