#include "loadout_ids.hpp"
#include "action_selection.hpp"
#include "weapon_switch.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/inventory_access.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void near(double a, double b, const char* message) { require(std::abs(a - b) < 1e-8, message); }
void selection() {
    const auto inventory = viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
    const auto actions = viewer::actionShortcuts(inventory);
    require(actions[0].skill && actions[0].equipment == viewer::handlingSlot && actions[1].skill && actions[1].equipment == viewer::punchSlot,
            "Hotbar must resolve both item IDs and the configured Punch skill");
    viewer::ActionSelection selection;
    selection.highlight(3);
    require(selection.selected() == 3 && selection.confirm(actions, 0) == 1 && !selection.open(),
            "A number preview must confirm exactly once");
    require(!selection.confirm(actions, 0), "A second click must not repeat confirmation");
    selection.highlight(2);
    require(!selection.confirm(actions, 0), "Confirming the current equipment must do nothing");
    selection.highlight(0);
    require(selection.confirm(actions, 0) == viewer::handlingSlot, "Slot 0 must select the object-handling skill");
    selection.highlight(7);
    require(actions[7].skill && selection.confirm(actions, 0) == viewer::kickSlot,
            "Slot 7 must select Kick");
    selection.highlight(8);
    require(selection.confirm(actions, 0) == viewer::stakeSlot, "Slot 8 must select the stored stake");
    selection.highlight(9);
    require(selection.confirm(actions, 0) == viewer::axeSlot, "Slot 9 must select Axe");
    selection.cycle(-1, actions, viewer::handlingSlot);
    require(selection.selected() == 9, "Wheel must wrap to the axe");
    selection.cycle(1, actions, 0);
    require(selection.selected() == 0, "Wheel must wrap from the axe to object handling");
    selection.close(); selection.cycle(1, {}, 0);
    require(!selection.open(), "An empty hotbar must not create a selection");
    selection.cycle(1,actions,viewer::craftedSlot);
    require(selection.confirm(actions,viewer::craftedSlot)==viewer::handlingSlot,
            "An item held outside the hotbar must still allow cycling to object handling");
}
void transitions() {
    auto inventory = viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
    viewer::Weapons weapons(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/weapons",
                            std::filesystem::path(VIEWER_ITEM_ROOT) / "inventory.toml", true);
    const auto unarmed = viewer::weaponSwitchTiming(inventory, weapons.state(viewer::punchSlot),
                                                      weapons.state(viewer::kickSlot));
    require(unarmed && unarmed->total() == 0, "Switching from Punch to Kick must use no storage");
    require(inventory.assignShortcut(7, loadoutId("molotov")) && viewer::actionShortcuts(inventory)[7].equipment == 5,
            "The player must be able to restore the Molotov shortcut");
    viewer::WeaponSwitch switching;
    weapons.trigger(true);
    require(!switching.begin(weapons, inventory, 0, 10) && weapons.fire(10),
            "Selecting the current weapon must not reset its trigger or charge time");
    require(switching.begin(weapons, inventory, 1, 11), "Valid weapon switch must start");
    const double duration = switching.timing()->total();
    require(duration > 1 && weapons.slot() == 0 && !weapons.fire(11), "Selection must put away the old weapon before equipping");
    require(!switching.begin(weapons, inventory, 2, 12), "Pending switches must not stack");
    near(switching.remaining(11.5), duration - .5, "Countdown must use simulation seconds");
    require(!switching.update(weapons, inventory, 11 + duration - .001) && weapons.slot() == 0,
            "A weapon must not equip before the entire delay");
    weapons.trigger(true);
    require(switching.update(weapons, inventory, 11 + duration) && weapons.slot() == 1 && !weapons.fire(11 + duration),
            "Completion must equip once without firing a click held during switching");
    require(!switching.update(weapons, inventory, 100) && !switching.pending(), "Completion must not repeat");
    const auto punch = viewer::weaponSwitchTiming(inventory, weapons.equipped(), weapons.state(viewer::punchSlot));
    require(punch && punch->draw == 0 && punch->storageAccess > 0,
            "Punch must have no storage/draw cost, while putting away its old weapon stays timed");
    near(punch->storageAccess, .7, "Switching to fists must charge only the old weapon's sling access");
    const auto fromPunch = viewer::weaponSwitchTiming(inventory, weapons.state(viewer::punchSlot), weapons.equipped());
    near(fromPunch->storageAccess, .7, "Switching from fists must charge only the new weapon's sling access");
    require(switching.begin(weapons, inventory, viewer::handlingSlot, 100), "Object handling must be selectable through the normal switch transaction");
    require(switching.update(weapons, inventory, 200) && weapons.slot() == viewer::handlingSlot, "Switching must finish equipping object handling");
    weapons.trigger(true);
    require(!weapons.fire(201) && !weapons.discard(), "Object handling must never fire or become a dropped equippable");
    require(switching.begin(weapons, inventory, viewer::swordSlot, 202) && switching.update(weapons, inventory, 203),
            "Sword must equip without a stored item or ammo");
    weapons.trigger(true);
    require(!weapons.fire(204) && !weapons.discard() && weapons.equipped().config.melee,
            "Sword must use gesture melee and must not become a dropped firearm");
    require(switching.begin(weapons, inventory, viewer::axeSlot, 205) && switching.update(weapons, inventory, 206),
            "Axe must equip as a skill without storage");
    weapons.trigger(true);
    require(!weapons.fire(207) && !weapons.discard() && weapons.equipped().config.melee,
            "Axe must use gesture melee without ammunition or a dropped equippable");
    const auto separate = viewer::weaponSwitchTiming(inventory, weapons.state(0), weapons.state(4));
    near(separate->storageAccess, 1.0, "Holster and vest pouch must each charge their access time");
    const auto sword = loadoutId("arming_sword");
    require(!weapons.equipCrafted(inventory,101) && !switching.begin(weapons,inventory,viewer::craftedSlot,210,101),
            "An absent instance cannot be equipped or drawn");
    require(switching.begin(weapons,inventory,viewer::craftedSlot,210,sword) && switching.update(weapons,inventory,220) &&
            switching.begin(weapons,inventory,viewer::handlingSlot,221) && switching.update(weapons,inventory,231) &&
            !weapons.craftedItem() && inventory.owns(sword) && !weapons.equip(viewer::craftedSlot),
            "Switching away must keep the sword in storage and clear the active model");
    require(!switching.begin(weapons,inventory,viewer::craftedSlot,232) &&
            switching.begin(weapons,inventory,viewer::craftedSlot,232,sword) && switching.update(weapons,inventory,242) &&
            switching.begin(weapons,inventory,0,243) && switching.update(weapons,inventory,253) && weapons.slot()==0,
            "Drawing a stored crafted item by ID must support ordinary timed switches in both directions");
}
void sharedStorageAndBothAdjustments() {
    const auto original = viewer::loadInventoryContents(VIEWER_ITEM_ROOT);
    viewer::InventoryContents contents;
    // Three distinct 1x1 items: old at the bottom, new in the middle and one blocker above.
    const auto& model = original.owned.at(loadoutId("pistol"));
    auto config = model.gameplay();
    config.drawTimeSeconds = .25;
    const auto pistol = viewer::Item(model.prototype(), {"Pistol", "weapon", 1, 1}, config, {});
    for (viewer::ItemId id : {1, 2, 3}) contents.owned.emplace(id, pistol.withId(id));
    viewer::WeaponState first{config};
    first.itemId = 1;
    auto second = first;
    second.itemId = 2;
    viewer::StorageLoadout loadout;
    loadout.backpack = viewer::StorageBackpack{};
    loadout.backpack->id = "test";
    loadout.backpack->grid = {1, 4, 2, {}, viewer::BackpackAccessConfig{.5, .25}};
    const auto reference = viewer::backpackStorageReference("test");
    contents.placements = {{1, {reference, 0, 3}}, {2, {reference, 0, 1}}, {3, {reference, 0, 0}}};
    viewer::PlayerInventory inventory(loadout, contents);
    const auto timing = viewer::weaponSwitchTiming(inventory, first, second);
    require(timing.has_value(), "Synthetic switch must have valid storage");
    near(timing->storageAccess, 3.0, "Shared storage must charge one base and both obstruction penalties, excluding the pair");
    near(timing->total(), 3.5, "Total must retain both draw operations");
    // Obstruction belongs to the new weapon; support belongs to the old one.
    contents.placements[2].y = 2;
    contents.placements[1].y = 0;
    contents.placements[3].y = 1;
    viewer::PlayerInventory reversed(loadout, contents);
    const auto reverse = viewer::weaponSwitchTiming(reversed, first, second);
    near(reverse->storageAccess, 2.25, "Shared base must retain the old weapon's support and the new weapon's obstruction");
    // Equal configuration values do not make separate compartments identical.
    loadout.equipment.push_back({"pouch", "POUCH", {{"main", "MAIN", 0, 0, {1, 4, 2}}}});
    contents.placements[2] = {"body/pouch/main", 0, 0};
    viewer::PlayerInventory different(loadout, contents);
    const auto across = viewer::weaponSwitchTiming(different, first, second);
    near(across->storageAccess, 3.75, "Different compartments must charge both bases plus the backpack support adjustment");
    const auto back = viewer::weaponSwitchTiming(different, second, first);
    near(back->storageAccess, 3.75, "Backpack adjustment must apply equally when drawing instead of storing the weapon");
}
void theoreticalRanges() {
    viewer::StorageGrid grid{2, 3, 2, {}, viewer::BackpackAccessConfig{.5, .25}};
    const auto range = viewer::inventoryAccessRange(grid);
    double minimum = 1e9, maximum = 0;
    // Exhaust every one-cell placement and other-cell occupancy, independently
    // verifying the claimed bounds are attainable and bound all combinations.
    for (int item = 0; item < 6; ++item) for (unsigned mask = 0; mask < 64; ++mask) {
        viewer::InventoryContainer container; container.grid = grid;
        for (int cell = 0; cell < 6; ++cell)
            if (cell != item && (mask & (1u << cell)))
                container.items.push_back({viewer::ItemId(cell+1), cell % 2, cell / 2, 1, 1});
        const auto access = viewer::inventoryAccess(container, {viewer::ItemId(item+1), item % 2, item / 2, 1, 1});
        minimum = std::min(minimum, access.seconds); maximum = std::max(maximum, access.seconds);
    }
    near(range.best, minimum, "Best theoretical access must be attainable");
    near(range.worst, maximum, "Worst theoretical access must be attainable");
    near(viewer::inventoryAccessRange(grid, 3).best, 2, "A full-height item must have no support or obstruction");
}
}
int main() {
    try { selection(); transitions(); sharedStorageAndBothAdjustments(); theoreticalRanges();
        std::cout << "Weapon selection, switching and access range checks passed\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
