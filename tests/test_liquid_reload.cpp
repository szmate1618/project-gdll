#include "loadout_ids.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/inventory_drag.hpp"
#include "weapon_reload.hpp"
#include "weapons.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
const std::filesystem::path root(VIEWER_ITEM_ROOT);
struct Bottles {
    viewer::PlayerInventory inventory = viewer::loadPlayerInventory(root);
    viewer::Weapons weapons{root/"storage/weapons", root/"inventory.toml", true};
    viewer::WeaponReload reload;
    const viewer::ItemId first = loadoutId("molotov"), front = loadoutId("molotovs_1"), top = loadoutId("molotovs_2");
    Bottles() {
        require(weapons.equip(5, first) && weapons.equipped().reserve == 2, "Expected three individual bottles");
    }
};

void liquidReload() {
    Bottles b;
    auto& inventory = b.inventory;
    auto& weapons = b.weapons;
    require(inventory.setLiquidFill(b.front, .33f) && inventory.setLiquidFill(b.top, 0) &&
            inventory.assignShortcut(9, b.first), "Could not prepare partial and empty reserves");
    weapons.syncAmmo(inventory);
    require(weapons.equipped().reserve == 1, "Empty bottles must not count as fueled Molotov reserves");
    const auto mass = inventory.carriedMassKg();
    weapons.trigger(true);
    require(weapons.fireAttempt(0, inventory, b.reload) == viewer::WeaponFireResult::fired &&
            !inventory.owns(b.first) && !weapons.carriedWeapon(b.first) && b.reload.pending() &&
            std::abs(mass - inventory.carriedMassKg() - .8f) < .0001f,
            "An accepted throw must immediately spend the bottle and its fuel");
    require(weapons.equipped().itemId == b.front && inventory.hotbar()[9] == b.front &&
            b.reload.update(weapons, inventory, 10) == 1 && weapons.equipped().reserve == 0 &&
            inventory.find(b.front)->liquidFillLitres() == .33f && inventory.owns(b.top) &&
            std::abs(mass - inventory.carriedMassKg() - .8f) < .0001f,
            "Retrieval must skip the faster empty bottle and preserve the partial bottle's identity and mass");
    require(!viewer::planWeaponReload(weapons.equipped(), inventory), "An intact bottle must not reload twice");
    weapons.trigger(true);
    require(weapons.fireAttempt(11, inventory, b.reload, [](float, float) { return false; }) == viewer::WeaponFireResult::none &&
            weapons.equipped().loaded == 1 && inventory.find(b.front)->liquidFillLitres() == .33f,
            "A rejected launch must preserve both the bottle and its fuel");
    weapons.trigger(false);
    weapons.trigger(true);
    const auto beforeLastThrow = inventory.carriedMassKg();
    require(weapons.fireAttempt(12, inventory, b.reload) == viewer::WeaponFireResult::fired &&
            !inventory.owns(b.front) && !weapons.carriedWeapon(b.front) && !b.reload.pending() &&
            weapons.slot() == viewer::handlingSlot && !inventory.hotbar()[9].item &&
            inventory.find(b.top)->liquidFillLitres() == 0 &&
            std::abs(beforeLastThrow - inventory.carriedMassKg() - .4892f) < .0001f,
            "The last fueled bottle must leave no shell and must not consume a poured-out bottle");
}

void reloadDuringMove(bool holdThrown) {
    Bottles b;
    auto& inventory = b.inventory;
    auto& weapons = b.weapons;
    const auto top = inventory.placements().at(b.top);
    const auto front = inventory.placements().at(b.front);
    require(weapons.equip(5, b.top) && inventory.setLiquidFill(b.top, .33f) &&
            inventory.assignShortcut(9, b.top), "Could not prepare the selected bottle");
    const auto mass = inventory.carriedMassKg();
    viewer::InventoryDrag drag(inventory);
    const auto picked = holdThrown ? b.top : loadoutId("pistol");
    require(drag.pickUp(picked), "Could not start overlapping move");
    weapons.trigger(true);
    require(weapons.fireAttempt(0, inventory, b.reload) == viewer::WeaponFireResult::fired && b.reload.pending() &&
            b.reload.update(weapons, inventory, b.reload.duration()) == 1 && !b.reload.pending(),
            "Retrieval must finish on schedule while moving items");
    const auto next = weapons.equipped().itemId;
    require(drag.held() && drag.held()->item == picked && inventory.placeholders().count(b.top) &&
            !inventory.owns(b.top) && !inventory.locationOf(b.top) && !inventory.shortcutItem(b.top) &&
            inventory.hotbar()[9] == next && !inventory.consumeGrenade(b.top) && weapons.equipped().reserve == 1 &&
            std::abs(mass - inventory.carriedMassKg() - .4892f) < .0001f,
            "The spent bottle must leave only a weightless frame while its shortcut follows the replacement");
    if (holdThrown) {
        require(!drag.release() && !drag.canAssignShortcut(), "An empty frame cannot be discarded or bound");
        drag.rotate(-1);
        require(drag.drop(front.storage, front.x, front.y).displaced == b.front && drag.advance(10) &&
                drag.held() && drag.held()->item == b.front && inventory.placements().at(b.top).storage == front.storage,
                "The empty frame must rotate and survive a swap until the chain finishes");
    } else {
        require(inventory.itemsIn(top.storage).empty() && inventory.layout().at(top.storage).items.at(0).item == b.top,
                "A stored placeholder must reserve space without appearing in storage queries");
    }
    drag.cancel();
    require(!drag.held() && inventory.placeholders().empty() && !inventory.placements().count(b.top) &&
            inventory.layout().at(top.storage).items.empty() && inventory.placements().at(b.front).storage == front.storage &&
            inventory.placements().at(loadoutId("pistol")).storage == "body/hip_holster/holster" &&
            weapons.equipped().itemId == next && weapons.equipped().loaded == 1 && weapons.equipped().reserve == 1,
            "Cancelling a move must restore only surviving items and leave the retrieval complete");
}

void emptiedDuringReload() {
    Bottles b;
    require(b.inventory.setLiquidFill(b.first, 0) && b.inventory.setLiquidFill(b.top, 0), "Could not drain bottles");
    b.weapons.syncAmmo(b.inventory);
    require(b.reload.begin(b.weapons, b.inventory, 10) && b.inventory.setLiquidFill(b.front, 0),
            "Could not prepare an emptied pending reserve");
    require(b.reload.update(b.weapons, b.inventory, 100) == 0 && b.inventory.owns(b.front) &&
            b.weapons.equipped().itemId == b.first && !b.weapons.equipped().loaded && !b.weapons.equipped().reserve,
            "A reserve emptied before completion must not create fuel or consume its empty container");
}

void drainedCarriedBottles() {
    Bottles b;
    auto& inventory = b.inventory;
    auto& weapons = b.weapons;
    require(weapons.discardItem(b.top) && weapons.storeWeapon(*inventory.find(b.top), {5, 1, 3}) &&
            inventory.setLiquidFill(b.top, 0), "Could not drain a stowed Molotov");
    weapons.syncAmmo(inventory);
    require(weapons.equipped().loaded == 1 && weapons.equip(5, b.top) &&
            !weapons.equipped().loaded && weapons.equipped().readyAt == 3 && weapons.equipped().reserve == 2,
            "Draining a stowed bottle must unload only that instance and preserve its cooldown");
    weapons.secondaryTrigger(true, 4);
    require(weapons.fireAttempt(7, inventory, b.reload) == viewer::WeaponFireResult::none && inventory.owns(b.top),
            "An already empty Molotov must never start a charge");
    weapons.secondaryTrigger(false, 7);
    require(inventory.setLiquidFill(b.front, .33f) && inventory.setLiquidFill(b.first, 0), "Could not prepare the spare");
    const auto mass = inventory.carriedMassKg();
    require(b.reload.begin(weapons, inventory, 8) && b.reload.update(weapons, inventory, 100) == 1 &&
            weapons.equipped().itemId == b.front && inventory.find(b.front)->liquidFillLitres() == .33f &&
            inventory.find(b.top)->liquidFillLitres() == 0 && inventory.carriedMassKg() == mass,
            "Manual retrieval must draw the fueled bottle without losing either shell");
    weapons.secondaryTrigger(true, 101);
    require(inventory.setLiquidFill(b.front, 0), "Could not drain the selected bottle during a charge");
    bool launched = false;
    require(weapons.fireAttempt(104, inventory, b.reload, [&](float, float) { launched = true; return true; }) ==
                viewer::WeaponFireResult::empty && !launched && weapons.equipped().loaded == 0 &&
            !b.reload.begin(weapons, inventory, 105),
            "A charge must recheck the selected bottle before launch even between inventory updates");
}
}
int main() {
    try {
        liquidReload(); reloadDuringMove(true); reloadDuringMove(false); emptiedDuringReload(); drainedCarriedBottles();
        std::cout << "Liquid bottle reload checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
