#pragma once

#include "item_id.hpp"
#include <toml++/toml.hpp>
#include <limits>
#include <map>

namespace viewer {
// Weapons and storage read the same template independently. Give its named
// entries temporary keys in name order, distinct from the first world IDs.
// ItemInstances replaces every key when issuing a real loadout.
inline std::map<std::string, ItemId> loadoutKeys(const toml::table& table) {
    std::map<std::string, ItemId> keys;
    for (const auto* section : {"weapons", "equipment", "ammo", "medical"}) {
        if (const auto* entries = table[section].as_table())
            for (const auto& entry : *entries) keys.emplace(entry.first.str(), 0);
    }
    auto next = std::numeric_limits<ItemId>::max() - keys.size();
    for (auto& entry : keys) entry.second = ++next;
    return keys;
}
} // namespace viewer
