#pragma once

#include "player_inventory.hpp"

namespace viewer {
// A pickup can join a stack only if the entire incoming quantity fits.
bool canMergePickup(const PlayerInventory& inventory, const Item& item, int quantity, const std::string& targetId);

// Lowest access time for the incoming item across equipped storage, without
// moving existing items. At equal time prefer a merge, then stable layout order.
std::optional<ItemPlacement> pickupPlacement(const PlayerInventory& inventory, const Item& item, int quantity);
} // namespace viewer
