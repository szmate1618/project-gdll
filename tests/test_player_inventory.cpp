#include "loadout_ids.hpp"
#include "inventory_fixture.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/inventory_drag.hpp"
#include "inventory/item_config.hpp"
#include <algorithm>
#include <iostream>
#include <cmath>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
viewer::InventoryDropCheck completeDrop(viewer::InventoryDrag& drag, const std::string& storage, int x, int y) {
    const auto result = drag.drop(storage, x, y);
    if (drag.pending()) drag.advance(drag.pending()->durationSeconds);
    return result;
}
void definitionsAndQueries() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    const auto pistol = viewer::loadItem(root / "storage/weapons", "pistol");
    require(pistol.id() == 0 && pistol.prototype() == "pistol" && pistol.inventory().width == 2 && pistol.inventory().height == 1,
        "Item must contain its inventory component");
    require(pistol.gameplay().id == "pistol" && pistol.gameplay().magazineCapacity == 12 &&
        pistol.gameplay().ammoType == "pistol_rounds" && !pistol.gameplay().automatic,
        "Item must contain the parsed gameplay component, not just its filename");
    require(pistol.hasTag("handgun") && !pistol.hasTag("long_gun"), "Item tag queries must use exact tags");
    const auto grenade = viewer::loadItem(root / "storage/weapons", "he_grenade");
    require(grenade.gameplay().grenade.has_value() && grenade.gameplay().grenade->fuseSeconds > 0,
        "Thrown weapon gameplay component was lost");
    auto inventory = viewer::loadPlayerInventory(root);
    require(inventory.owns(loadoutId("pistol")) && !inventory.owns(99999) && inventory.find(99999) == nullptr,
        "Ownership queries must distinguish unknown IDs");
    require(inventory.hasType("weapon") && !inventory.hasType("food"), "Type queries must use inventory component types");
    require(inventory.hasTag("long_gun") && !inventory.hasTag("gun"), "Category query must use exact tags");
    const auto rifles = inventory.findByTag("long_gun");
    require(rifles.size() == 3 && inventory.findByType("weapon").size() == 14 && inventory.findByTag("food").empty(),
        "Item queries must return the matching owned items");
    for (const auto& found : rifles)
        require(found.item->hasTag("long_gun") && found.location.kind == viewer::InventoryLocationKind::Storage &&
            found.location.placement->storage == inventory.placements().at(found.item->id()).storage, "Category results must include current location");
    require(!inventory.locationOf(99999) && inventory.itemsIn("missing").empty(), "Unknown items/compartments must return no results");
    require(inventory.itemsIn("body/hip_holster/holster").at(0).item->id() == loadoutId("pistol"), "Compartment query must identify the stored item");
}
void queriesFollowTransactions() {
    auto inventory = inventory_fixture::crowdedBackpack(VIEWER_ITEM_ROOT);
    const std::string pack = "backpack/tactical_backpack/main";
    const auto sniperStart = *inventory.locationOf(loadoutId("sniper"))->placement;
    const auto initialPackSize = inventory.itemsIn(pack).size();
    {
        viewer::InventoryDrag drag(inventory);
        drag.pickUp(loadoutId("sniper"));
        require(inventory.owns(loadoutId("sniper")) && inventory.locationOf(loadoutId("sniper"))->kind == viewer::InventoryLocationKind::Hand &&
            !inventory.locationOf(loadoutId("sniper"))->placement, "Held item must remain owned and report in-hand location");
        require(inventory.itemsIn(pack).size() + 1 == initialPackSize, "Held item must leave its storage query");
        drag.rotate(1);
        require(completeDrop(drag, "body/left_shoulder_sling/carry", 0, 0).result == viewer::InventoryDrop::Free, "Sniper move failed");
        const auto placed = inventory.locationOf(loadoutId("sniper"));
        require(placed->kind == viewer::InventoryLocationKind::Storage && placed->placement->rotation == 90 &&
            placed->placement->storage == "body/left_shoulder_sling/carry", "Location must follow a completed rotated move");
        drag.pickUp(loadoutId("submachine_gun"));
        completeDrop(drag, pack, 3, 0); // Exchange with the shotgun.
        require(inventory.locationOf(loadoutId("shotgun"))->kind == viewer::InventoryLocationKind::Hand &&
            inventory.locationOf(loadoutId("submachine_gun"))->placement->x == 3, "Location queries must reflect both sides of a swap");
        const auto primary = inventory.findByTag("long_gun");
        std::size_t inHand = 0;
        for (const auto& match : primary) inHand += match.location.kind == viewer::InventoryLocationKind::Hand;
        require(primary.size() == 3 && inHand == 1, "Category queries must include the displaced held item");
        // Controller destruction rolls back the pending swap, preserving the
        // earlier completed sniper move and leaving no orphaned held item.
    }
    require(!inventory.held() && inventory.locationOf(loadoutId("shotgun"))->placement->x == 3 &&
        inventory.locationOf(loadoutId("submachine_gun"))->placement->x == 0, "Transaction lifetime must restore pending placements");
    require(inventory.locationOf(loadoutId("sniper"))->placement->storage != sniperStart.storage,
        "Cancelling a later transaction must preserve earlier completed moves");
}
void ammoQuantities() {
    auto inventory = viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
    require(inventory.ammoCount("pistol_rounds") == 120 && inventory.ammoCount("smg_rounds") == 300 &&
        inventory.ammoCount("shotgun_shells") == 48 && inventory.ammoCount("sniper_rounds") == 30 &&
        inventory.ammoCount("he_grenades") == 0, "Only ammunition belongs in the stack totals");
    int grenades = 0;
    for (const auto& [id, item] : inventory.items()) if (item.gameplay().isHEGrenade()) {
        require(id && item.id() == id && !item.inventory().stackable && !inventory.setQuantity(id, 1),
            "An HE grenade must be an individually placed weapon");
        ++grenades;
    }
    require(grenades == 6, "The starting loadout must still carry six HE grenades");
    const auto start = *inventory.locationOf(loadoutId("pistol_rounds_1"))->placement;
    require(!inventory.consume(99999, 1) && !inventory.consume(loadoutId("pistol"), 1) &&
        !inventory.consume(loadoutId("pistol_rounds_1"), -1) && !inventory.consume(loadoutId("pistol_rounds_1"), 61),
        "Invalid consumption must not change any stack");
    require(inventory.consume(loadoutId("pistol_rounds_1"), 60) && inventory.quantity(loadoutId("pistol_rounds_1")) == 0 &&
        inventory.ammoCount("pistol_rounds") == 60, "Consumption must update the selected stack and its type total");
    const auto empty = inventory.locationOf(loadoutId("pistol_rounds_1"));
    require(inventory.owns(loadoutId("pistol_rounds_1")) && empty->kind == viewer::InventoryLocationKind::Storage &&
        empty->placement->storage == start.storage && empty->placement->x == start.x && empty->placement->y == start.y,
        "An empty ammo stack must retain ownership and its exact storage footprint");
    require(!inventory.setQuantity(loadoutId("pistol_rounds_1"), 61) && !inventory.setQuantity(loadoutId("pistol_rounds_1"), -1) &&
        !inventory.setQuantity(loadoutId("pistol"), 1) && inventory.setQuantity(loadoutId("pistol_rounds_1"), 12),
        "Authoritative quantities must respect item stack limits");
    viewer::InventoryDrag drag(inventory);
    require(drag.pickUp(loadoutId("pistol_rounds_1")) && inventory.consume(loadoutId("pistol_rounds_1"), 2),
        "Dragging must preserve mutable ammo stack identity");
    drag.cancel();
    require(inventory.quantity(loadoutId("pistol_rounds_1")) == 10 && inventory.locationOf(loadoutId("pistol_rounds_1"))->placement->x == start.x,
        "Cancelling a drag must restore placement without resurrecting consumed ammo");
}
void constructionRejectsInvalidState() {
    const auto storage = viewer::loadStorageLoadout(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage");
    const auto original = viewer::loadInventoryContents(VIEWER_ITEM_ROOT);
    const auto rejects = [&](const viewer::InventoryContents& contents) {
        try { viewer::PlayerInventory invalid(storage, contents); }
        catch (const std::exception&) { return; }
        throw std::runtime_error("PlayerInventory accepted inconsistent ownership or locations");
    };
    auto contents = original;
    contents.placements.erase(loadoutId("pistol"));
    rejects(contents);
    contents = original;
    contents.hotbar[9] = 99999;
    rejects(contents);
    contents = original;
    contents.owned.insert_or_assign(loadoutId("pistol"), original.owned.at(loadoutId("sniper")));
    rejects(contents);
    contents = original;
    contents.quantities.erase(loadoutId("pistol_rounds_1"));
    rejects(contents);
    contents = original;
    contents.quantities[loadoutId("pistol_rounds_1")] = 61;
    rejects(contents);
    contents = original;
    contents.quantities[loadoutId("pistol")] = 1;
    rejects(contents);
}
void metreQuantities() {
    auto inventory = viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
    const auto* tape = inventory.find(loadoutId("duct_tape"));
    const auto* wire = inventory.find(loadoutId("wire_spool"));
    require(tape && wire && inventory.quantity(loadoutId("duct_tape")) == 10000 && inventory.quantity(loadoutId("wire_spool")) == 20000 &&
            viewer::itemQuantityScale(tape->inventory()) == 1000,
        "Starting tape and wire supplies must retain authored metre quantities as millimetres");
    require(inventory.consume(loadoutId("duct_tape"),1275) && inventory.quantity(loadoutId("duct_tape")) == 8725 &&
            viewer::formatItemQuantity(tape->inventory(),inventory.quantity(loadoutId("duct_tape"))) == "8.725 m",
        "Fractional consumption must be exact in runtime quanta");
    require(!inventory.setQuantity(loadoutId("duct_tape"),50001) && !inventory.consume(loadoutId("duct_tape"),8726) &&
            inventory.quantity(loadoutId("duct_tape")) == 8725 && inventory.setQuantity(loadoutId("duct_tape"),1),
        "Metre-stack limits and failed consumption must preserve the remaining quantity");
    require(inventory.consume(loadoutId("duct_tape"),1) && inventory.owns(loadoutId("duct_tape")) && inventory.quantity(loadoutId("duct_tape")) == 0,
        "The final millimetre must be consumable without discarding the empty item");
    const auto* broom = inventory.find(loadoutId("broom"));
    require(broom && !broom->inventory().stackable, "A broom must remain one equippable item");
    for (const auto* name : {"handle","head"}) {
        const auto& parts = broom->inventory().model.parts;
        const auto found = std::find_if(parts.begin(),parts.end(),[&](const auto& part) { return part.name == name; });
        require(found != parts.end() && found->material == "wood",
            "Broom handle and head must retain wood component metadata");
    }
}
void authoritativePlacements() {
    auto inventory = viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
    require(inventory.consumeGrenade(loadoutId("molotovs_2")),"Could not clear the top pocket placement fixture");
    inventory.consume(loadoutId("pistol_rounds_1"), 3);
    auto placements = inventory.placements();
    placements[loadoutId("pistol_rounds_1")] = {"backpack/tactical_backpack/top_quick_access", 0, 0};
    require(inventory.synchronizePlacements(placements) &&
        inventory.locationOf(loadoutId("pistol_rounds_1"))->placement->storage == "backpack/tactical_backpack/top_quick_access" &&
        inventory.quantity(loadoutId("pistol_rounds_1")) == 57, "Authoritative placements must preserve live ammo quantities");
    auto invalid = placements;
    invalid[loadoutId("pistol_rounds_1")] = invalid.at(loadoutId("pistol_rounds_2"));
    require(!inventory.synchronizePlacements(invalid) &&
        inventory.locationOf(loadoutId("pistol_rounds_1"))->placement->storage == "backpack/tactical_backpack/top_quick_access",
        "Overlapping authoritative placements must be rejected without partial updates");
    invalid = placements;
    invalid.erase(loadoutId("pistol"));
    require(!inventory.synchronizePlacements(invalid), "Incomplete authoritative ownership must be rejected");
    invalid = placements;
    invalid[99999] = invalid.at(loadoutId("pistol"));
    require(!inventory.synchronizePlacements(invalid), "Unexpected authoritative item IDs must be rejected");
    viewer::InventoryDrag drag(inventory);
    drag.pickUp(loadoutId("pistol_rounds_1"));
    require(!inventory.synchronizePlacements(placements) && inventory.held()->item == loadoutId("pistol_rounds_1"),
        "Authoritative placements must not replace an active local drag");
    drag.cancel();
    require(inventory.synchronizePlacements(placements), "Completed drag cancellation must permit authoritative synchronization");
}
void liquidFillState() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory=viewer::loadPlayerInventory(root);
    const auto* can=inventory.definition("gasoline_can");
    require(can && !can->id() && inventory.definition("bottle"),
        "World container prototypes must be available without occupying player storage");
    const auto original=inventory.find(loadoutId("molotov"))->liquidFillLitres();
    viewer::InventoryDrag drag(inventory);
    require(drag.pickUp(loadoutId("molotov")) && inventory.setLiquidFill(loadoutId("molotov"),.35f) &&
            std::abs(inventory.find(loadoutId("molotov"))->liquidFillLitres()-.35f)<1e-6f,
        "A held liquid container must retain changes to its own fill");
    drag.cancel();
    require(std::abs(inventory.find(loadoutId("molotov"))->liquidFillLitres()-.35f)<1e-6f &&
            !inventory.setLiquidFill(loadoutId("molotov"),1) && !inventory.setLiquidFill(loadoutId("pistol"),0),
        "Restoring a held item must preserve fill and reject incompatible liquid updates");
    require(inventory.setLiquidFill(loadoutId("molotov"),original) &&
            !viewer::itemStacksCompatible(*inventory.find(loadoutId("molotovs_1")),*inventory.find(loadoutId("molotovs_2"))),
        "Individual reserve bottles must never merge into stacks");
    const auto spent = loadoutId("molotovs_1"), next = loadoutId("molotovs_2");
    require(!inventory.consumeGrenade(spent, loadoutId("he_grenade")) &&
            inventory.consumeGrenade(spent, next) && !inventory.owns(spent) && inventory.owns(next) &&
            inventory.owns(loadoutId("molotov")) && !inventory.quantity(next),
        "A bottle must be replaced only by another physical Molotov");
}
void heldSoakingMetadata() {
    auto inventory=viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
    viewer::InventoryDrag drag(inventory);
    require(drag.pickUp(loadoutId("rags")),"Could not retrieve the rag stack fixture");
    const auto wet=inventory.find(loadoutId("rags"))->withTag("soaked_alcohol").withPartTag(0,"soaked_alcohol");
    require(inventory.setItemTags(wet) && inventory.find(loadoutId("rags"))->hasTag("soaked_alcohol") &&
            inventory.quantity(loadoutId("rags"))==4 && inventory.held()->item==loadoutId("rags"),
        "Synchronizing a held prop's soaking metadata must preserve ownership, count and the hand transaction");
    drag.cancel();
    require(inventory.find(loadoutId("rags"))->inventory().model.parts[0].tags==wet.inventory().model.parts[0].tags,
        "Returning a rag stack to storage must preserve its soaked part tags");
}
void editableShortcuts() {
    auto inventory = viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
    const auto placement = inventory.placements().at(loadoutId("pistol"));
    const auto mass = inventory.carriedMassKg();
    require(inventory.assignShortcut(8, loadoutId("pistol")) && inventory.assignShortcut(9, viewer::Shortcut::forSkill("punch")),
        "Owned items and registered skills must be assignable");
    require(!inventory.assignShortcut(-1, loadoutId("pistol")) && !inventory.assignShortcut(10, loadoutId("pistol")) &&
        !inventory.assignShortcut(8, 99999) && !inventory.assignShortcut(9, viewer::Shortcut::forSkill("missing")),
        "Invalid shortcut requests must be rejected");
    require(inventory.swapShortcuts(8, 9) && inventory.hotbar()[8] == viewer::Shortcut::forSkill("punch") && inventory.hotbar()[9] == loadoutId("pistol"),
        "Slot swaps must exchange only their references");
    require(inventory.carriedMassKg() == mass && inventory.placements().at(loadoutId("pistol")).storage == placement.storage,
        "Shortcut edits must preserve physical storage and mass");
    viewer::InventoryDrag drag(inventory);
    require(drag.pickUp(loadoutId("pistol")) && drag.canAssignShortcut(), "A simple cursor pickup must be bindable");
    drag.rotate(1);
    require(drag.canAssignShortcut() && !inventory.assignShortcut(1, loadoutId("pistol")),
        "Restore a cursor-held item before changing its shortcut");
    drag.cancel();
    require(inventory.placements().at(loadoutId("pistol")).rotation == placement.rotation, "Binding must preserve the original rotation");
    require(drag.pickUp(loadoutId("pistol")) && drag.release(), "Could not release the assigned weapon");
    inventory.rememberGroundShortcut(loadoutId("pistol"), 42);
    require(!inventory.owns(loadoutId("pistol")) && inventory.shortcutItem(loadoutId("pistol")) && inventory.hotbar()[9] == loadoutId("pistol") &&
        inventory.shortcutGround(loadoutId("pistol")) == 42 && inventory.carriedMassKg() < mass,
        "World bindings must keep their item identity without retaining carried mass");
    const auto item = *inventory.shortcutItem(loadoutId("pistol"));
    require(inventory.assignShortcut(2, 0) && inventory.assignShortcut(9, 0) && !inventory.shortcutItem(loadoutId("pistol")) &&
        inventory.shortcutGround(loadoutId("pistol")) == 0, "Clearing the last reference must discard remembered metadata");
    require(inventory.insert(item, 0, placement) && inventory.hotbar()[2].empty() && inventory.hotbar()[9].empty(),
        "Inserting an item directly must leave manually cleared shortcuts empty");
    auto crowded = inventory_fixture::crowdedBackpack(VIEWER_ITEM_ROOT);
    viewer::InventoryDrag swaps(crowded);
    require(swaps.pickUp(loadoutId("submachine_gun")), "Could not begin swap fixture");
    completeDrop(swaps, "backpack/tactical_backpack/main", 3, 0);
    require(swaps.held() && !swaps.canAssignShortcut(), "Binding must not silently roll back a completed storage swap");
}
} // namespace
int main() {
    try { definitionsAndQueries(); queriesFollowTransactions(); ammoQuantities(); metreQuantities(); constructionRejectsInvalidState(); authoritativePlacements(); liquidFillState(); heldSoakingMetadata(); editableShortcuts();
        std::cout << "Player inventory components and query checks passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
