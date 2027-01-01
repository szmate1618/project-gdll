#include "loadout_ids.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/inventory_drag.hpp"
#include "inventory/pickup_placement.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
constexpr auto vest = "body/vest/right";
constexpr auto mainBag = "backpack/pack/main";
constexpr auto pocket = "backpack/pack/top";
PlayerInventory emptyInventory() {
    StorageLoadout storage;
    storage.equipment.push_back({"vest", "Vest", {{"right", "Right", 0, 0, {2, 2, .3}}}});
    auto& pack = storage.backpack.emplace();
    pack.id = "pack";
    pack.grid = {8, 6, 2};
    pack.slots.push_back({"top", "Top", 0, 0, {2, 2, .6}});
    return PlayerInventory(storage, {});
}
void stacks(const PlayerInventory& catalog) {
    auto inventory = emptyInventory();
    const auto& rounds = *catalog.find(loadoutId("pistol_rounds_1"));
    const auto& shells = *catalog.find(loadoutId("shotgun_shells_1"));
    require(inventory.insert(rounds, 60, {vest, 0, 0}) && inventory.insert(shells, 7, {vest, 1, 0}) &&
            inventory.insert(rounds.withId(108), 19, {pocket, 0, 0}) &&
            inventory.insert(rounds.withId(103), 52, {mainBag, 0, 0}) &&
            inventory.insert(shells.withId(110), 2, {mainBag, 1, 0}), "Could not load ready ammo");
    require(inventory.consume(rounds.id(), 60), "Could not deplete vest");
    inventory.replenishReadyAccess();
    require(inventory.quantity(rounds.id()) == 60 && inventory.ammoCount("pistol_rounds") == 71 &&
            inventory.quantity(shells.id()) == 9 && inventory.quantity(110) == 0,
            "Refill must use matching units from both pack compartments and respect stack limits");
    InventoryDrag drag(inventory);
    require(drag.pickUp(rounds.id()) && drag.drop(mainBag, 2, 0).result == InventoryDrop::Free &&
            drag.advance(10), "Could not move out the ready stack");
    inventory.replenishReadyAccess();
    require(inventory.itemsIn(vest).size() == 1 && inventory.vacantSlots().empty(),
            "Explicit removal left a reservation");
}
void bottles(const PlayerInventory& catalog) {
    auto inventory = emptyInventory();
    const auto& bottle = *catalog.find(loadoutId("molotovs_1"));
    const auto& rounds = *catalog.find(loadoutId("pistol_rounds_1"));
    require(inventory.insert(bottle, 0, {vest, 0, 0, 90}) &&
            inventory.insert(bottle.withId(104).withLiquidFill(0), 0, {mainBag, 0, 0}) &&
            inventory.insert(bottle.withId(106).withLiquidFill(.35f), 0, {pocket, 0, 0}) &&
            inventory.consumeGrenade(bottle.id()), "Could not consume the ready bottle");
    require(!inventory.owns(bottle.id()) && inventory.vacantSlots().size() == 1,
            "A used bottle should leave a vacant two-cell reservation");
    const auto other = pickupPlacement(inventory, rounds, 2);
    const auto match = pickupPlacement(inventory, bottle, 0);
    require(other && other->storage == vest && other->y == 1 && match && match->storage == vest &&
            match->y == 0 && match->rotation == 90, "Only a matching bottle can occupy the reserved row");
    inventory.replenishReadyAccess();
    const auto& restored = inventory.placements().at(106);
    require(inventory.vacantSlots().empty() && restored.storage == vest && restored.rotation == 90 &&
            inventory.find(106)->liquidFillLitres() == .35f && inventory.placements().at(104).storage == mainBag,
            "A refill must move the fueled bottle intact and skip empty bottles");
    require(inventory.consumeGrenade(106), "Could not consume the replacement");
    inventory.replenishReadyAccess();
    require(inventory.vacantSlots().size() == 1, "An unsuccessful refill lost its reservation");
    require(!inventory.insert(rounds, 1, {vest, 1, 0, 45}) && inventory.vacantSlots().size() == 1,
            "An invalid placement erased a reservation");
    require(inventory.insert(rounds, 1, {vest, 1, 0}) && inventory.vacantSlots().empty(),
            "Explicit ground placement should override a vacant reservation");
}
void pendingBottleSwap(const PlayerInventory& catalog) {
    auto inventory = emptyInventory();
    const auto& bottle = *catalog.find(loadoutId("molotovs_1"));
    const auto& spare = *catalog.find(loadoutId("molotovs_2"));
    InventoryDrag drag(inventory);
    require(inventory.insert(bottle, 0, {vest, 0, 0}) && inventory.insert(spare, 0, {mainBag, 0, 0}) &&
            drag.pickUp(spare.id()) && drag.drop(vest, 0, 0).result == InventoryDrop::Swap && drag.pending(),
            "Could not start a bottle swap");
    require(inventory.consumeGrenade(bottle.id()) && drag.advance(10) &&
            drag.held() && drag.held()->item == bottle.id() && !inventory.owns(bottle.id()),
            "A pending swap must pick up the frame of a consumed target");
    require(drag.drop(pocket, 0, 0).result == InventoryDrop::Free && !drag.advance(.1) &&
            inventory.placeholders().size() == 1 && drag.advance(10) && !drag.held() &&
            inventory.placeholders().empty() && inventory.layout().at(pocket).items.empty() &&
            inventory.placements().at(spare.id()).storage == vest && inventory.vacantSlots().empty(),
            "Completing a swap must keep the replacement and remove the frame");
    require(drag.pickUp(spare.id()) && inventory.consumeGrenade(spare.id()) &&
            drag.drop(vest, 1, 0).result == InventoryDrop::Free && drag.advance(10) &&
            inventory.items().empty() && inventory.placements().empty() && inventory.vacantSlots().size() == 1 &&
            inventory.vacantSlots().front().placement.x == 0,
            "Ready access must remember the consumed supply's original slot, even if its frame moves");
}
void stones(const PlayerInventory& catalog) {
    auto inventory = emptyInventory();
    const auto stone = catalog.find(loadoutId("hunting_knife"))->withFootprint(1, 1).withTag("stone").withTag("replenishable");
    const auto& stake = *catalog.find(loadoutId("stake"));
    require(stake.hasTag("throwable") && readyAccessAffinity(stake).empty(),
            "Throwability alone must not opt equipment into replenishment");
    require(inventory.insert(stone, 0, {vest, 0, 0}) &&
            inventory.insert(stone.withId(110), 0, {mainBag, 0, 0}) &&
            inventory.insert(stone.withId(105), 0, {mainBag, 1, 0}) &&
            inventory.insert(*catalog.find(loadoutId("pistol_rounds_1")), 2, {mainBag, 2, 0}), "Could not insert stones");
    InventoryDrag drag(inventory);
    require(drag.pickUp(stone.id()) && drag.release(true), "Could not throw a stone");
    const auto other = pickupPlacement(inventory, *catalog.find(loadoutId("pistol")), 0);
    require(other && other->storage == vest && other->y == 1, "An automatic pickup overlapped a stone reservation");
    require(drag.pickUp(loadoutId("pistol_rounds_1")) && drag.drop(vest, 0, 0).result == InventoryDrop::Free,
            "Could not start a manual override");
    drag.cancel();
    require(inventory.vacantSlots().size() == 1, "Cancelled override forgot the stone");
    inventory.replenishReadyAccess();
    require(inventory.itemsIn(vest).size() == 1 && inventory.itemsIn(mainBag).size() == 2 &&
            inventory.vacantSlots().empty(), "Rest must replace just the thrown stone");
    const auto replacement = inventory.itemsIn(vest).front().item->id();
    require(drag.pickUp(replacement) && drag.release(), "Could not drop the replacement");
    inventory.replenishReadyAccess();
    require(inventory.itemsIn(vest).empty(), "An intentional drop must clear the stone affinity");
}
void mixedStoneSizes(const PlayerInventory& catalog) {
    auto inventory = emptyInventory();
    const auto stone = catalog.find(loadoutId("hunting_knife"))->withFootprint(1, 1).withTag("stone").withTag("replenishable");
    const auto large = stone.withFootprint(2, 1);
    require(inventory.insert(large.withId(107), 0, {vest, 0, 0}) &&
            inventory.insert(stone, 0, {vest, 0, 1}) &&
            inventory.insert(stone.withId(101), 0, {mainBag, 0, 0}) &&
            inventory.insert(large.withId(102), 0, {mainBag, 1, 0}), "Could not insert mixed stones");
    InventoryDrag drag(inventory);
    require(drag.pickUp(107) && drag.release(true) && drag.pickUp(stone.id()) && drag.release(true),
            "Could not throw both stones");
    inventory.replenishReadyAccess();
    require(inventory.vacantSlots().empty() && inventory.placements().at(101).y == 1 &&
            inventory.placements().at(102).storage == vest, "Small stone blocked the only large footprint");
}
void taggedSupplies() {
    auto inventory = emptyInventory();
    ItemInventoryConfig config;
    config.type = "equipment"; config.name = "Throwing dart"; config.width = config.height = 1;
    config.maxStack = 5; config.stackable = true;
    const auto dart = Item("dart", config, {}, {"throwable", "replenishable"}).withId(111);
    const auto other = Item("other_dart", config, {}, dart.tags()).withId(112);
    require(inventory.insert(dart, 0, {vest, 0, 0}) && inventory.insert(other, 3, {mainBag, 0, 0}) &&
            inventory.insert(dart.withId(110), 2, {mainBag, 1, 0}), "Could not insert tagged supplies");
    require(!canMergePickup(inventory, other, 1, dart.id()), "Unrelated supply can merge into the reserved stack");
    inventory.replenishReadyAccess();
    require(inventory.quantity(111) == 2 && inventory.quantity(112) == 3,
            "Tagged stacks must match their descriptor across instance IDs");
    InventoryDrag drag(inventory);
    require(drag.pickUp(111) && drag.release(true) &&
            inventory.insert(dart.withId(109), 3, {mainBag, 2, 0}), "Could not throw a complete stack");
    inventory.replenishReadyAccess();
    require(inventory.placements().at(109).storage == vest && inventory.quantity(109) == 3,
            "Throwing a complete stack should reserve its space for a nonempty replacement");
}
}
int main() {
    try {
        const auto catalog = viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
        stacks(catalog);
        bottles(catalog);
        pendingBottleSwap(catalog);
        stones(catalog);
        mixedStoneSizes(catalog);
        taggedSupplies();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
