#pragma once

#include "player_inventory.hpp"
#include <filesystem>

namespace viewer {
// Loadout keys link placements and shortcuts in the validated template.
// Call ItemInstances::issueLoadout on each fresh authoritative player copy.
std::map<std::string, ItemId> loadoutItemIds(const std::filesystem::path& resourceRoot);
InventoryContents loadInventoryContents(const std::filesystem::path& resourceRoot);
PlayerInventory loadPlayerInventory(const std::filesystem::path& resourceRoot);
} // namespace viewer
