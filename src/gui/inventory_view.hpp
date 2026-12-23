#pragma once

#include <string>
#include "ground_items.hpp"

namespace Rml { class ElementDocument; }
namespace viewer {
class PlayerInventory;
struct StorageLoadout;
std::string storageName(const StorageLoadout& storage, const std::string& reference);
// Rebuilds storage markup after a placement changes; the held item is omitted.
void populateInventory(Rml::ElementDocument& document, const PlayerInventory& inventory);
void describeBodySlot(Rml::ElementDocument& document, const PlayerInventory& inventory, const std::string& reference);
// Updates quantities in place so gameplay consumption keeps selection/drag DOM valid.
void refreshInventoryQuantities(Rml::ElementDocument& document, const PlayerInventory& inventory, const Weapons* weapons = nullptr);
void populateInventoryDetails(Rml::ElementDocument& document, const PlayerInventory& inventory, const std::string& selected,
                              const GroundItem* ground, const Weapons* weapons, int groundRotation = 0);
InventoryContainer populateGroundInventory(Rml::ElementDocument& document, const std::vector<GroundItem>& items);
}
