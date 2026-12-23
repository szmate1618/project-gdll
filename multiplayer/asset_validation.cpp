#include "asset_validation.hpp"
#include "protocol.hpp"
#include "prepared_map.hpp"
#include <stdexcept>

namespace multiplayer {
void validateSessionGlb(const std::filesystem::path& path) {
    viewer::validateSelfContainedGlb(path);
}
viewer::Model loadSessionMap(const std::filesystem::path& path) {
    viewer::MapSource source(path);
    return viewer::loadSceneMap(source, true);
}
void validateSessionZombies(const viewer::ZombieLayer& zombies) {
    if (zombies.instances.size() > maxZombies)
        throw std::runtime_error("Zombie population exceeds multiplayer capacity");
    for (std::size_t i = 0; i < zombies.assets.size(); ++i)
        if (zombies.assets[i].skeleton.size() > maxBones)
            throw std::runtime_error("Zombie asset " + std::to_string(i) + " has " +
                std::to_string(zombies.assets[i].skeleton.size()) +
                " skeleton nodes; multiplayer supports at most " + std::to_string(maxBones));
}
} // namespace multiplayer
