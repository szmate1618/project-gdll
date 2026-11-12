#pragma once

#include "inventory/item.hpp"
#include "muzzle_flash.hpp"
#include <cstdint>
#include <vector>

namespace viewer {
class Weapons;
class PlayerInventory;
struct TorchFlame {
    glm::vec3 point{0};
    float size = .18f;
    std::uint32_t seed = 0;
};
// Soaking is string metadata. Water stays soaked but cannot supply a flame.
bool itemHasTorchParts(const Item& item);
const Item* equippedTorchItem(const Weapons& weapons,const PlayerInventory& inventory);
// Transform the actual fuel-soaked cloth parts into the requested frame.
std::vector<TorchFlame> itemTorchFlames(const Item& item,const glm::mat4& modelToSpace,
    glm::vec3 up = {0,1,0});
std::vector<MuzzleFlashLight> torchLights(const std::vector<TorchFlame>& flames,double seconds);
} // namespace viewer
