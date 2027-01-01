#include "loadout_ids.hpp"
#include "inventory_fixture.hpp"
#include "inventory/inventory_drag.hpp"
#include "inventory/inventory_config.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
viewer::InventoryDropCheck completeDrop(viewer::InventoryDrag& drag, const std::string& storage, int x, int y) {
    const auto result = drag.drop(storage, x, y);
    if (drag.pending()) drag.advance(drag.pending()->durationSeconds);
    return result;
}
bool same(const std::map<viewer::ItemId, viewer::ItemPlacement>& a, const std::map<viewer::ItemId, viewer::ItemPlacement>& b) {
    if (a.size() != b.size()) return false;
    for (const auto& [id, placement] : a) {
        const auto found = b.find(id);
        if (found == b.end()) return false;
        const auto& other = found->second;
        if (placement.storage != other.storage || placement.x != other.x || placement.y != other.y || placement.rotation != other.rotation) return false;
    }
    return true;
}
void rotationAndBoundaries() {
    const auto storage = inventory_fixture::storage(VIEWER_ITEM_ROOT);
    auto inventory = inventory_fixture::crowdedBackpack(VIEWER_ITEM_ROOT);
    const auto original = inventory.placements();
    const auto shortcuts = inventory.hotbar();
    viewer::InventoryDrag drag(inventory);
    require(!drag.pickUp(99999) && !drag.held(), "Missing item must not start dragging");
    require(drag.pickUp(loadoutId("sniper")) && !drag.pickUp(loadoutId("pistol")), "Only one item may be held");
    require(inventory.placements().count(loadoutId("sniper")) == 0 && inventory.items().count(loadoutId("sniper")) == 1, "Pickup must remove placement but retain ownership");
    const std::string sling = "body/left_shoulder_sling/carry";
    require(drag.preview(sling, 0, 0).result == viewer::InventoryDrop::Rejected, "Horizontal sniper must not fit a vertical sling");
    drag.rotate(1);
    require(drag.held()->rotation == 90 && drag.preview(sling, 0, 0).result == viewer::InventoryDrop::Free, "Quarter turn must allow the sniper in its sling");
    require(completeDrop(drag, sling, 0, 1).result == viewer::InventoryDrop::Rejected && drag.held(), "Partial out-of-bounds placement must leave item held");
    require(completeDrop(drag, sling, -1, 0).result == viewer::InventoryDrop::Rejected, "Negative cell must be rejected");
    require(completeDrop(drag, sling, 0, 0).result == viewer::InventoryDrop::Free && !drag.held(), "Free drop must finish the transaction");
    const auto moved = inventory.placements();
    drag.pickUp(loadoutId("sniper")); drag.rotate(-1);
    require(drag.held()->rotation == 0, "Reverse wheel must turn counterclockwise");
    drag.rotate(-1); require(drag.held()->rotation == 270, "Reverse rotation must wrap");
    drag.rotate(4); require(drag.held()->rotation == 270, "Full turn must preserve orientation");
    drag.cancel();
    require(same(inventory.placements(), moved) && !same(inventory.placements(), original), "Cancel must preserve earlier completed moves");
    require(inventory.hotbar() == shortcuts, "Storage dragging must not change hotbar assignments");
    // Configured rotated placements use the same geometry as live dragging.
    const auto layout = inventory.layout();
    require(layout.at(sling).items.at(0).width == 2 && layout.at(sling).items.at(0).height == 5, "Rotated footprint must be rendered vertically");
}
void swapChains() {
    viewer::StorageLoadout storage;
    viewer::StorageBackpack backpack;
    backpack.id = "test"; backpack.grid = {10, 6, 0}; storage.backpack = backpack;
    const std::string pack = "backpack/test/main";
    viewer::InventoryContents contents;
    for (viewer::ItemId id : {1, 2, 3}) {
        const auto key = std::to_string(id);
        viewer::WeaponConfig gameplay; gameplay.id = key;
        contents.owned.emplace(id, viewer::Item(key, {key, "weapon", 2, 1}, gameplay, {}).withId(id));
    }
    contents.placements[1] = {pack, 0, 0, 180};
    contents.placements[2] = {pack, 3, 0, 0};
    contents.placements[3] = {pack, 6, 0, 0};
    viewer::PlayerInventory inventory(storage, contents);
    const auto original = inventory.placements();
    viewer::InventoryDrag drag(inventory);
    drag.pickUp(1);
    // Only one cell overlaps B, which must still be exchanged.
    require(drag.preview(pack, 2, 0).displaced == 2, "Partial overlap must identify the displaced item");
    require(completeDrop(drag, pack, 2, 0).result == viewer::InventoryDrop::Swap && drag.held()->item == 2, "Swap must immediately pick up B");
    require(completeDrop(drag, pack, 5, 0).displaced == 3 && drag.held()->item == 3, "Swap chains must pick up the next item");
    require(inventory.placements().size() == 2 && inventory.items().size() == 3, "Swap must conserve all items");
    drag.cancel();
    require(!drag.held() && same(inventory.placements(), original), "Cancel must restore the entire chain, including initial rotations");
    drag.pickUp(1); completeDrop(drag, pack, 2, 0);
    require(completeDrop(drag, pack, 0, 0).result == viewer::InventoryDrop::Free, "Displaced item must fit the now-vacant original area");
    const auto finished = inventory.placements();
    drag.cancel(); require(same(inventory.placements(), finished), "Cancel after completing a chain must do nothing");
    drag.pickUp(3); drag.rotate(1);
    require(drag.held()->rotation == 90, "Held rotation was not applied");
    drag.cancel(); require(same(inventory.placements(), finished), "A new cancel must not undo a prior chain");
    // A wide held footprint intersects both A and B, which may not be displaced together.
    contents.placements = inventory.placements();
    const auto c = contents.owned.at(3);
    contents.owned.insert_or_assign(3, viewer::Item(c.prototype(), {"C", "weapon", 5, 1}, c.gameplay(), {}).withId(c.id()));
    contents.placements[3] = {pack, 0, 3, 0};
    viewer::PlayerInventory wideInventory(storage, contents);
    viewer::InventoryDrag wide(wideInventory);
    wide.pickUp(3);
    require(completeDrop(wide, pack, 0, 0).result == viewer::InventoryDrop::Rejected && wide.held()->item == 3, "Overlapping multiple items must reject the drop");
    require(wideInventory.placements().count(1) && wideInventory.placements().count(2), "Rejected drop must retain both occupied items");
    wide.cancel();
}
void consumptionDuringPlacement() {
    auto inventory = viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
    const auto source = loadoutId("molotovs_1"), other = loadoutId("molotovs_2");
    const auto first = loadoutId("pistol_rounds_1"), second = loadoutId("pistol_rounds_2");
    const auto destination = inventory.placements().at(second);
    viewer::InventoryDrag drag(inventory);
    require(drag.pickUp(first) && drag.drop(destination.storage, destination.x, destination.y).result == viewer::InventoryDrop::Merge &&
            drag.pending() && inventory.consumeGrenade(source) && drag.advance(10),
            "A different supply being consumed interrupted an ammo merge");
    require(!drag.held() && !inventory.placements().count(source) && inventory.placeholders().empty(),
            "A completed merge left a consumed footprint behind");
    require(drag.pickUp(other), "Could not hold the remaining bottle");
    drag.rotate(2);
    const auto top = "backpack/tactical_backpack/top_quick_access";
    require(drag.drop(top, 0, 0).result == viewer::InventoryDrop::Free && drag.pending() &&
            inventory.consumeGrenade(other) && !drag.advance(.1) && inventory.placeholders().count(other) &&
            drag.advance(10) && !drag.held() && inventory.placeholders().empty() && inventory.layout().at(top).items.empty(),
            "A bottle consumed during placement must keep its timer and leave the destination empty");
}
void tagRestrictions() {
    auto storage = inventory_fixture::storage(VIEWER_ITEM_ROOT);
    auto inventory = inventory_fixture::crowdedBackpack(VIEWER_ITEM_ROOT);
    const auto original = inventory.placements();
    const std::string holster = "body/hip_holster/holster";
    viewer::InventoryDrag drag(inventory);
    drag.pickUp(loadoutId("he_grenade"));
    // The grenade fits and overlaps exactly one item, but its tag forbids a swap.
    require(drag.preview(holster, 0, 0).result == viewer::InventoryDrop::Rejected &&
        completeDrop(drag, holster, 0, 0).result == viewer::InventoryDrop::Rejected,
        "A forbidden tag must reject both preview and occupied-slot placement");
    require(drag.held()->item == loadoutId("he_grenade") && inventory.placements().count(loadoutId("pistol")), "Rejected swap must preserve the held and stored items");
    drag.cancel(); require(same(original, inventory.placements()), "Rejected placement must be fully cancellable");
    drag.pickUp(loadoutId("pistol"));
    for (const auto* sling : {"body/left_shoulder_sling/carry", "body/right_shoulder_sling/carry"})
        require(completeDrop(drag, sling, 0, 0).result == viewer::InventoryDrop::Rejected, "Pistol must not enter either sling even though it fits");
    drag.cancel();
    for (const auto id : {loadoutId("submachine_gun"), loadoutId("shotgun"), loadoutId("sniper")}) {
        for (const auto* sling : {"body/left_shoulder_sling/carry", "body/right_shoulder_sling/carry"}) {
            drag.pickUp(id); drag.rotate(1);
            require(completeDrop(drag, sling, 0, 0).result == viewer::InventoryDrop::Free, "Each rotated long gun must be accepted by either sling");
            drag.pickUp(id);
            const auto& start = original.at(id);
            drag.rotate(-1);
            require(completeDrop(drag, start.storage, start.x, start.y).result == viewer::InventoryDrop::Free, "Long guns must still fit unrestricted backpack storage");
        }
    }
    drag.pickUp(loadoutId("pistol"));
    require(completeDrop(drag, holster, 0, 0).result == viewer::InventoryDrop::Free, "Matching handgun tag must allow the holster");
    // Multiple allowed tags mean any match, not all tags; this is data-driven.
    auto alternateStorage = storage;
    alternateStorage.equipment[0].slots[0].grid.allowedTags = {"utility", "grenade", "handgun"};
    viewer::PlayerInventory alternateInventory(alternateStorage, inventory_fixture::contents(VIEWER_ITEM_ROOT));
    viewer::InventoryDrag alternate(alternateInventory);
    alternate.pickUp(loadoutId("he_grenade"));
    require(alternate.preview(holster, 0, 0).result == viewer::InventoryDrop::Swap,
        "A non-first allowed tag must be sufficient for placement");
    alternate.cancel();
}
void ammoMerging() {
    viewer::StorageLoadout storage;
    viewer::StorageBackpack backpack;
    backpack.id = "test"; backpack.grid = {4, 2, .5}; storage.backpack = backpack;
    const std::string pack = "backpack/test/main";
    viewer::InventoryContents contents;
    for (viewer::ItemId id : {1, 2})
        contents.owned.emplace(id, viewer::Item("pistol_rounds", {"Pistol rounds", "ammo", 1, 1, "pistol_rounds", true, 60}, {}, {"ammo"}).withId(id));
    contents.quantities = {{1, 10}, {2, 54}};
    contents.placements[1] = {pack, 0, 0};
    contents.placements[2] = {pack, 1, 0};
    viewer::PlayerInventory inventory(storage, contents);
    viewer::InventoryDrag drag(inventory);
    require(drag.pickUp(1) && drag.drop(pack, 1, 0).result == viewer::InventoryDrop::Merge && drag.pending(),
        "Dropping compatible ammo onto a stack with room must begin a timed merge");
    require(inventory.quantity(1) == 10 && inventory.quantity(2) == 54,
        "Pending merge must not transfer rounds early");
    drag.cancel();
    require(inventory.quantity(1) == 10 && inventory.quantity(2) == 54 &&
        inventory.locationOf(1)->placement->x == 0, "Cancelling merge must preserve both stacks");
    drag.pickUp(1); completeDrop(drag, pack, 1, 0);
    require(inventory.quantity(1) == 4 && inventory.quantity(2) == 60 && !drag.held() &&
        inventory.locationOf(1)->placement->x == 0 && inventory.locationOf(2)->placement->x == 1,
        "Partial merge must fill the target and restore the remainder to its source footprint");
    drag.pickUp(1);
    require(completeDrop(drag, pack, 1, 0).result == viewer::InventoryDrop::Merge && !drag.held() &&
        inventory.quantity(1) == 4 && inventory.quantity(2) == 60 &&
        inventory.locationOf(1)->placement->x == 0 && inventory.locationOf(2)->placement->x == 1,
        "A full target must remain a no-op merge that preserves both stack footprints");
    inventory.consume(2, 10);
    drag.pickUp(1); completeDrop(drag, pack, 1, 0);
    require(inventory.quantity(1) == 0 && inventory.quantity(2) == 54 &&
        inventory.owns(1) && inventory.locationOf(1)->placement->x == 0 &&
        inventory.placements().size() == 2, "Complete merge must retain the empty stack and both footprints");
    drag.pickUp(1);
    require(completeDrop(drag, pack, 1, 0).result == viewer::InventoryDrop::Merge && !drag.held() &&
        inventory.quantity(1) == 0 && inventory.quantity(2) == 54 &&
        inventory.locationOf(1)->placement->x == 0 && inventory.locationOf(2)->placement->x == 1,
        "An empty source must remain a no-op merge that preserves both stack footprints");
}
void craftingStackMerging() {
    viewer::StorageLoadout storage;
    viewer::StorageBackpack backpack;
    backpack.id = "test"; backpack.grid = {4,2,.5}; storage.backpack = backpack;
    const std::string pack = "backpack/test/main";
    viewer::ItemInventoryConfig tape{"Duct tape","equipment",1,1,"",true,50000,"duct_tape"};
    tape.quantityUnit = "m";
    auto wire = tape; wire.name = "Wire spool"; wire.acoustics = "wire_spool";
    auto nails = tape; nails.name = "Nails"; nails.acoustics = "nail"; nails.quantityUnit = "count"; nails.maxStack = 100;
    viewer::InventoryContents contents;
    contents.owned.emplace(1,viewer::Item("supply",tape,{}, {"crafting","bind"}).withId(1));
    contents.owned.emplace(2,viewer::Item("supply",tape,{}, {"crafting","bind"}).withId(2));
    contents.owned.emplace(3,viewer::Item("supply",wire,{}, {"crafting","bind"}).withId(3));
    contents.owned.emplace(4,viewer::Item("supply",nails,{}, {"crafting"}).withId(4));
    contents.quantities = {{1,1250},{2,49500},{3,2000},{4,20}};
    for (const auto& placement : std::array<std::pair<viewer::ItemId,int>,4>{{{1,0},{2,1},{3,2},{4,3}}})
        contents.placements[placement.first] = {pack,placement.second,0};
    viewer::PlayerInventory inventory(storage,contents);
    viewer::InventoryDrag drag(inventory);
    require(drag.pickUp(1) && drag.preview(pack,2,0).result == viewer::InventoryDrop::Swap &&
            drag.preview(pack,3,0).result == viewer::InventoryDrop::Swap,
        "Different crafting definitions or quantity units must swap instead of merging");
    drag.cancel();
    require(drag.pickUp(1) && drag.drop(pack,1,0).result == viewer::InventoryDrop::Merge && drag.pending(),
        "Stacks of the same metre-based item must begin a timed merge");
    require(inventory.quantity(1) == 1250 && inventory.quantity(2) == 49500,
        "A pending fractional merge must preserve all source quantities");
    drag.advance(drag.pending()->durationSeconds);
    require(inventory.quantity(1) == 750 && inventory.quantity(2) == 50000 &&
            inventory.quantity(3) == 2000 && inventory.quantity(4) == 20 && !drag.held(),
        "A fractional merge must fill the target exactly without changing unrelated supplies");
    require(inventory.locationOf(1)->placement->x == 0 && inventory.locationOf(2)->placement->x == 1,
        "Metre-stack merging must retain both storage footprints");
}
} // namespace
int main() {
    try { rotationAndBoundaries(); swapChains(); consumptionDuringPlacement(); tagRestrictions(); ammoMerging(); craftingStackMerging(); std::cout << "Inventory drag checks passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
