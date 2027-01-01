#pragma once

#include "loadout_ids.hpp"

namespace inventory_fixture {
// Fixed crowded backpack for swap, obstruction and pointer tests. Keep these
// scenarios independent of changes to the player's starting loadout.
inline viewer::StorageLoadout storage(const std::filesystem::path& root) {
    auto result = viewer::loadStorageLoadout(root / "storage");
    result.equipment.resize(4); // Holster, pouch and both slings, without spare belt space.
    result.equipment.at(1) = {"chest_pouch", "Chest pouch",
        {{"pouch", "CHEST POUCH", 0, 0, {2, 2, .65}, viewer::StorageBodyAnchor{0, .23}}}};
    return result;
}

inline viewer::InventoryContents contents(const std::filesystem::path& root) {
    auto result = viewer::loadInventoryContents(root);
    // These swap tests intentionally keep the original fixed set of items.
    for (const auto* key : {"molotov","molotovs_1","molotovs_2","bandages","painkillers","splints","advanced_bandages",
                          "he_grenade_3","he_grenade_4","he_grenade_5","he_grenade_6",
                          "stake","canopy","support_stake","support_stake_2",
                          "duct_tape","wire_spool","rags","nails","broom","reference_axe","arming_sword","cleaver","knife",
                          "screwdriver","hammer","paring_knife","utility_knife","hunting_knife","machete"}) {
        const auto id = loadoutId(key);
        result.owned.erase(id); result.placements.erase(id); result.quantities.erase(id);
    }
    result.hotbar[7] = {};
    result.hotbar[8] = viewer::Shortcut::forSkill("sword");
    const auto pack = "backpack/tactical_backpack/main";
    result.placements.at(loadoutId("pistol")) = {"body/hip_holster/holster", 0, 0};
    result.placements.at(loadoutId("he_grenade")) = {"body/chest_pouch/pouch", 0, 0};
    result.placements.at(loadoutId("submachine_gun")) = {pack, 0, 0};
    result.placements.at(loadoutId("shotgun")) = {pack, 3, 0};
    result.placements.at(loadoutId("sniper")) = {pack, 0, 2};
    result.placements.at(loadoutId("pistol_rounds_1")) = {pack, 7, 0};
    result.placements.at(loadoutId("pistol_rounds_2")) = {pack, 7, 1};
    for (int index = 1; index <= 5; ++index)
        result.placements.at(loadoutId("smg_rounds_" + std::to_string(index))) = {pack, 7, index + 1};
    result.placements.at(loadoutId("shotgun_shells_1")) = {pack, 7, 7};
    result.placements.at(loadoutId("shotgun_shells_2")) = {pack, 7, 8};
    result.placements.at(loadoutId("sniper_rounds_1")) = {"backpack/tactical_backpack/right_side", 0, 0};
    result.placements.at(loadoutId("he_grenade_2")) = {"backpack/tactical_backpack/right_side", 0, 1};
    return result;
}

inline viewer::PlayerInventory crowdedBackpack(const std::filesystem::path& root) {
    return {storage(root), contents(root)};
}
} // namespace inventory_fixture
