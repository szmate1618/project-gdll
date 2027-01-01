#pragma once

#include "inventory/player_inventory.hpp"
#include <map>
#include <stdexcept>

namespace multiplayer::test {
// Locate the exact starting copy by its configured cells before moving it.
// Several stacks can share a prototype. Never assume an ID or allocation order.
inline std::map<std::string, std::string> startingItems(const viewer::PlayerInventory& config,
                                                        const viewer::PlayerInventory& inventory) {
    std::map<std::string, std::string> ids;
    for (const auto& [key, expected] : config.placements()) {
        for (const auto& [id, actual] : inventory.placements()) {
            if (actual.storage == expected.storage && actual.x == expected.x && actual.y == expected.y &&
                actual.rotation == expected.rotation && inventory.find(id)->prototype() == config.find(key)->prototype()) {
                ids.emplace(key, id);
                break;
            }
        }
        if (!ids.count(key)) throw std::runtime_error("Missing starting item " + key);
    }
    return ids;
}
} // namespace multiplayer::test
