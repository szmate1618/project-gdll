#pragma once

#include "item.hpp"
#include <filesystem>

namespace viewer {
// A complete custom equippable definition, with zero or more authored grips.
// The prototype records provenance; reconstruction does not require a catalogued base.
struct CraftedItemData {
    ItemId id = 0;
    std::string prototype, name, acoustics;
    int width=1, height=1;
    std::vector<std::string> tags;
    ItemModelConfig model;
    std::vector<ItemGrip> grips;
    std::optional<float> meleeDamage{};
};
CraftedItemData captureCraftedItem(const Item& item);
Item restoreCraftedItem(const CraftedItemData& data); // Validates all bounded geometry and metadata.

// Files use schema 6 TOML in LF form. Other schemas are rejected.
// Saving validates a temporary file before atomically replacing the definition.
void saveCraftedItem(const std::filesystem::path& path,const Item& item);
Item loadCraftedItem(const std::filesystem::path& path);
std::string craftedItemPrototype(const std::filesystem::path& path);
}
