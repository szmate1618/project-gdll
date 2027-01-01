#pragma once

#include "item_id.hpp"
#include <toml++/toml.hpp>
#include <limits>
#include <map>
#include <stdexcept>

namespace viewer {
struct LoadoutWeapon {
    std::string prototype;
    int loaded;
};

// A single weapon may use its prototype as its key and just specify rounds.
// Named copies have independent placements, shortcuts and magazines.
inline LoadoutWeapon loadoutWeapon(const std::string& key, const toml::node& node) {
    const auto* entry = node.as_table();
    const auto prototype = entry ? (*entry)["item"].value_or(std::string{}) : key;
    const auto loaded = entry ? (*entry)["loaded"].value_exact<std::int64_t>() : node.value_exact<std::int64_t>();
    if (entry && entry->contains("quantity"))
        throw std::runtime_error("inventory.toml: weapon " + key + " cannot have a stack quantity");
    if (prototype.empty() || prototype.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos ||
        !loaded || *loaded < 0 || *loaded > std::numeric_limits<int>::max())
        throw std::runtime_error("inventory.toml: invalid weapon or loaded round count for " + key);
    return {prototype, static_cast<int>(*loaded)};
}

// Weapons and storage read the same template independently. Give its named
// entries temporary keys in name order, distinct from the first world IDs.
// ItemInstances replaces every key when issuing a real loadout.
inline std::map<std::string, ItemId> loadoutKeys(const toml::table& table) {
    std::map<std::string, ItemId> keys;
    for (const auto* section : {"weapons", "equipment", "ammo", "medical"}) {
        if (const auto* entries = table[section].as_table())
            for (const auto& entry : *entries)
                if (!keys.emplace(entry.first.str(), 0).second)
                    throw std::runtime_error("inventory.toml: duplicate owned item ID " + std::string(entry.first.str()));
    }
    auto next = std::numeric_limits<ItemId>::max() - keys.size();
    for (auto& entry : keys) entry.second = ++next;
    return keys;
}
} // namespace viewer
