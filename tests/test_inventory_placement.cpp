#include "loadout_ids.hpp"
#include <algorithm>
#include "inventory/inventory_placement.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/inventory_access.hpp"
#include "inventory/pickup_placement.hpp"

#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void rejects(const viewer::StorageLoadout& storage, const viewer::InventoryContents& inventory, const char* reason) {
    try { viewer::buildInventoryLayout(storage, inventory); }
    catch (const std::exception& error) {
        require(std::string(error.what()).find(reason) != std::string::npos, "Placement error omitted its reason");
        return;
    }
    throw std::runtime_error("Invalid placement was accepted");
}
void placements() {
    const auto storage = viewer::loadStorageLoadout(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage");
    const auto inventory = viewer::loadInventoryContents(VIEWER_ITEM_ROOT);
    const auto layout = viewer::buildInventoryLayout(storage, inventory);
    require(inventory.placements.size() == inventory.owned.size(), "Every starter weapon and ammo stack needs a placement");
    for (const auto& [id, side] : {std::pair{loadoutId("shotgun"), "left"}, std::pair{loadoutId("submachine_gun"), "right"}}) {
        const auto& sling = layout.at(std::string("body/") + side + "_shoulder_sling/carry");
        require(sling.items.size() == 1 && sling.items[0].item == id && sling.items[0].width == 2 &&
            inventory.placements.at(id).rotation == 90, "Long guns must start vertically in their assigned slings");
    }
    const auto& holster = layout.at("body/hip_holster/holster");
    require(holster.items.size() == 1 && holster.items[0].item == loadoutId("pistol") &&
        holster.items[0].width == 2 && holster.items[0].height == 1, "Pistol must fill the 2x1 holster");
    require(!layout.count("body/chest_pouch/pouch"), "Chest pouch must be replaced by the vest");
    const auto& vest = storage.equipment.at(1);
    require(vest.id == "tactical_vest" && vest.slots.size() == 6, "Vest must have six pouches");
    for (const auto& slot : vest.slots) {
        const auto& pouch = layout.at(viewer::bodyStorageReference(vest.id, slot.id));
        require(pouch.grid.width == 1 && pouch.grid.height == 2 && pouch.items.size() == 2,
            "Each 1x2 vest pouch must start completely full");
        for (const auto& item : pouch.items)
            require(item.width == 1 && item.height == 1 &&
                (inventory.owned.at(item.item).inventory().type == "ammo" || inventory.owned.at(item.item).gameplay().isHEGrenade()),
                "Vest must contain only ammo stacks and grenades");
    }
    for (const auto& slot : storage.equipment.at(4).slots) {
        const auto& belt = layout.at(viewer::bodyStorageReference("utility_belt", slot.id));
        require(belt.items.size() == 1 && inventory.owned.at(belt.items.front().item).gameplay().isHEGrenade(),
            "Every belt cell must carry a separate grenade");
    }
    const auto& backpack = layout.at("backpack/tactical_backpack/main");
    const auto sniper = std::find_if(backpack.items.begin(),backpack.items.end(),[](const auto& item) { return item.item==loadoutId("sniper"); });
    require(sniper!=backpack.items.end() &&
        sniper->width == 2 && sniper->height == 5 && inventory.placements.at(loadoutId("sniper")).rotation == 90,
        "Sniper must start vertically in the backpack");
    const auto axe = std::find_if(backpack.items.begin(),backpack.items.end(),[](const auto& item) { return item.item==loadoutId("reference_axe"); });
    require(axe!=backpack.items.end() && axe->width == 2 && axe->height == 5,
        "The reference axe must fit its authored footprint in the starter backpack");
    const auto& scabbard = layout.at("backpack/tactical_backpack/scabbard");
    require(scabbard.items.size() == 1 && scabbard.items.front().item == loadoutId("arming_sword") &&
        scabbard.items.front().width == 5 && scabbard.items.front().height == 1,
        "The Arming Sword must fit horizontally in its scabbard");
    const auto& utility = layout.at("backpack/tactical_backpack/front_utility");
    require(utility.items.size() == 5 &&
        inventory.placements.at(loadoutId("molotov")).storage == "backpack/tactical_backpack/front_utility" &&
        inventory.placements.at(loadoutId("molotovs_1")).storage == "backpack/tactical_backpack/front_utility",
        "The equipped bottle and one spare Molotov must share the front utility pocket");
    for (const auto id : {loadoutId("advanced_bandages"),loadoutId("painkillers"),loadoutId("splints")})
        require(inventory.placements.at(id).storage == "backpack/tactical_backpack/front_utility" &&
                inventory.placements.at(id).x >= 2, "New medical supplies must fit beside the two bottles");
    require(inventory.placements.at(loadoutId("molotovs_2")).storage=="backpack/tactical_backpack/top_quick_access" &&
            !inventory.owned.at(loadoutId("molotovs_1")).inventory().stackable && !inventory.owned.at(loadoutId("molotovs_2")).inventory().stackable,
        "Spare Molotov bottles must occupy separate nonstackable storage footprints");
    auto changed = inventory;
    changed.owned.emplace(0, inventory.definitions->at("pistol"));
    rejects(storage, changed, "instance ID");
    changed = inventory;
    changed.placements.at(loadoutId("pistol")).storage = "body/left_shoulder_sling/carry";
    rejects(storage, changed, "allowed tag");
    changed = inventory;
    const auto& pistol = changed.owned.at(loadoutId("pistol"));
    changed.owned.insert_or_assign(loadoutId("pistol"), viewer::Item(pistol.prototype(), pistol.inventory(), pistol.gameplay(), {"ranged"}).withId(pistol.id()));
    rejects(storage, changed, "allowed tag");
    changed = inventory;
    changed.placements.erase(loadoutId("pistol"));
    rejects(storage, changed, "required");
    changed = inventory;
    changed.placements.at(loadoutId("pistol")).storage = "body/jacket/left_pocket";
    rejects(storage, changed, "unavailable storage");
    changed = inventory;
    changed.placements.at(loadoutId("pistol")).x = 2;
    rejects(storage, changed, "outside");
    changed = inventory;
    changed.placements.at(loadoutId("he_grenade")) = changed.placements.at(loadoutId("sniper"));
    rejects(storage, changed, "overlaps");
    changed = inventory;
    changed.placements.at(loadoutId("sniper")).y = -1;
    rejects(storage, changed, "outside");
    changed = inventory;
    changed.placements.at(loadoutId("sniper")).y = 9;
    rejects(storage, changed, "outside");
    changed = inventory;
    changed.owned.erase(loadoutId("pistol"));
    rejects(storage, changed, "not owned");
    auto missingEquipment = storage;
    missingEquipment.equipment.clear();
    rejects(missingEquipment, inventory, "unavailable storage");
    auto missingBackpack = storage;
    missingBackpack.backpack.reset();
    rejects(missingBackpack, inventory, "unavailable storage");
}
void boundariesAndExternalPockets() {
    const auto storage = viewer::loadStorageLoadout(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage");
    const auto original = viewer::loadInventoryContents(VIEWER_ITEM_ROOT);
    viewer::InventoryContents inventory;
    inventory.owned.emplace(loadoutId("pistol"), original.owned.at(loadoutId("pistol")));
    inventory.owned.emplace(loadoutId("he_grenade"), original.owned.at(loadoutId("he_grenade")));
    // The 2x1 pistol and 1x1 grenade may touch edges in the backpack.
    inventory.placements[loadoutId("pistol")] = {"backpack/tactical_backpack/main", 0, 0};
    inventory.placements[loadoutId("he_grenade")] = {"backpack/tactical_backpack/main", 2, 0};
    require(viewer::buildInventoryLayout(storage, inventory).at("backpack/tactical_backpack/main").items.size() == 2,
        "Touching edges must not count as overlap");
    inventory.placements[loadoutId("he_grenade")] = {"backpack/tactical_backpack/left_side", 0, 1};
    require(viewer::buildInventoryLayout(storage, inventory).at("backpack/tactical_backpack/left_side").items.size() == 1,
        "External backpack pockets must resolve to their own grids");
    inventory.placements[loadoutId("he_grenade")].y = 2;
    rejects(storage, inventory, "outside");
    inventory.placements[loadoutId("he_grenade")] = {"backpack/tactical_backpack/main", 7, 9};
    viewer::buildInventoryLayout(storage, inventory); // Exact bottom/right corner is valid.
    const auto grenade = inventory.owned.at(loadoutId("he_grenade"));
    auto footprint = grenade.inventory(); footprint.width = 2;
    inventory.owned.insert_or_assign(loadoutId("he_grenade"), viewer::Item(grenade.prototype(), footprint, grenade.gameplay(), grenade.tags()).withId(grenade.id()));
    rejects(storage, inventory, "outside");
}
void pickupAccess() {
    const auto catalog = viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
    const auto& pistol = *catalog.find(loadoutId("pistol"));
    const auto& ammo = *catalog.find(loadoutId("pistol_rounds_1"));
    viewer::StorageLoadout storage;
    auto& pack = storage.backpack.emplace();
    pack.id = "test";
    pack.grid = {3, 5, 2, {}, viewer::BackpackAccessConfig{.5, .25}};
    pack.slots = {{"pocket", "Pocket", 0, 0, {2, 1, 1.5}},
                  {"sling", "Sling", 0, 0, {2, 5, .1, {"long_gun"}}}};
    viewer::PlayerInventory inventory(storage, {});
    const auto main = viewer::backpackStorageReference(pack.id);
    const auto pocket = viewer::backpackStorageReference(pack.id, "pocket");
    const auto first = viewer::pickupPlacement(inventory, pistol, 0);
    require(first && first->storage == pocket,
        "Pickup must skip incompatible fast storage and beat the first available main-grid cell");
    require(inventory.insert(ammo.withFootprint(1, 3), 60, {main, 2, 2}), "Could not set up support");
    const auto supported = viewer::pickupPlacement(inventory, pistol, 0);
    require(supported && supported->storage == main && supported->x == 2 && supported->y == 0 &&
            supported->rotation == 90, "A supported vertical pistol should beat the faster pocket's base time");
    require(inventory.insert(pistol, 0, *supported), "The chosen rotation must actually fit");
    const auto& bag = inventory.layout().at(main);
    require(viewer::inventoryAccess(bag, viewer::inventoryRectangle(pistol, *supported)).seconds == 1.25,
        "Pickup scoring disagrees with access after insertion");
    require(inventory.insert(ammo.withId(101), 50, {pocket, 1, 0}), "Could not set up a partial stack");
    const auto merge = viewer::pickupPlacement(inventory, ammo, 10);
    const auto separate = viewer::pickupPlacement(inventory, ammo, 11);
    require(merge && merge->storage == pocket && merge->x == 1 && separate && separate->storage == pocket &&
            separate->x == 0, "Prefer a whole-stack merge at equal time, but never overfill the destination");
    require(!viewer::pickupPlacement(inventory, *catalog.find(loadoutId("stake")), 0),
        "An oversized item has no pickup destination");
}
} // namespace
int main() {
    try {
        placements(); boundariesAndExternalPockets(); pickupAccess();
        std::cout << "Inventory placement checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
