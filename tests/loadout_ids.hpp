#pragma once

#include "inventory/inventory_config.hpp"

// Unit fixtures working directly with the unissued inventory.toml template.
// Live multiplayer tests resolve the corresponding player copy by placement.
inline const auto& loadoutIds() {
    static const auto keys = viewer::loadoutItemIds(std::filesystem::path(__FILE__).parent_path().parent_path());
    return keys;
}
inline viewer::ItemId loadoutId(const std::string& key) {
    return loadoutIds().at(key);
}
