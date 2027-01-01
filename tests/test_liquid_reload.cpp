#include "loadout_ids.hpp"
#include "inventory/inventory_config.hpp"
#include "weapon_reload.hpp"
#include "weapons.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
void liquidReload() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory=viewer::loadPlayerInventory(root);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    require(weapons.equip(5),"Could not equip the Molotov fixture");
    weapons.trigger(true);
    require(weapons.fireAttempt(0,inventory)==viewer::WeaponFireResult::fired &&
            inventory.find(loadoutId("molotov"))->liquidFillLitres()==0,"Throwing must spend the bottle's fuel");
    require(inventory.setLiquidFill(loadoutId("molotovs_1"),.33f) && inventory.setLiquidFill(loadoutId("molotovs_2"),0),
        "Could not prepare full and empty reserve bottles");
    require(inventory.ammoCount("molotovs")==1,"Empty bottles must not count as fueled Molotov reserves");
    const auto plan=viewer::planWeaponReload(weapons.equipped(),inventory);
    require(plan && plan->source==loadoutId("molotovs_1"),"Reload selection must skip the faster-access empty bottle");
    viewer::WeaponReload reload;
    require(reload.begin(weapons,inventory,10) && reload.update(weapons,inventory,100)==1,
        "Could not reload a partially filled reserve bottle");
    require(!inventory.owns(loadoutId("molotovs_1")) && inventory.owns(loadoutId("molotovs_2")) &&
            std::abs(inventory.find(loadoutId("molotov"))->liquidFillLitres()-.33f)<1e-6f && weapons.equipped().loaded==1,
        "Reloading must move the actual fill and consume exactly one whole reserve bottle");
    require(!viewer::planWeaponReload(weapons.equipped(),inventory),"A complete throwable slot must not reload twice");
    weapons.trigger(true);
    require(weapons.fireAttempt(101,inventory,[](float) { return false; })==viewer::WeaponFireResult::none &&
            weapons.equipped().loaded==1 && inventory.find(loadoutId("molotov"))->liquidFillLitres()==.33f,
        "A rejected launch must preserve both the round and its fuel");
    weapons.trigger(false);
    weapons.trigger(true);
    require(weapons.fireAttempt(102,inventory)==viewer::WeaponFireResult::fired &&
            weapons.equipped().loaded==0 && inventory.find(loadoutId("molotov"))->liquidFillLitres()==0,
        "A partially filled Molotov must still fire once");
}
void emptiedDuringReload() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory=viewer::loadPlayerInventory(root);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    require(weapons.equip(5),"Could not equip the Molotov fixture");
    weapons.trigger(true);
    require(weapons.fireAttempt(0,inventory)==viewer::WeaponFireResult::fired,"Could not empty the throwable slot");
    inventory.setLiquidFill(loadoutId("molotovs_2"),0);
    viewer::WeaponReload reload;
    require(reload.begin(weapons,inventory,10) && inventory.setLiquidFill(loadoutId("molotovs_1"),0),
        "Could not prepare an emptied pending reserve");
    require(reload.update(weapons,inventory,100)==0 && inventory.owns(loadoutId("molotovs_1")) && weapons.equipped().loaded==0,
        "A reserve emptied before completion must not create fuel or consume its empty container");
}
void drainedCarriedBottles() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory=viewer::loadPlayerInventory(root);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    const auto spare=inventory.find(loadoutId("molotov"))->withId(101);
    const auto pocket=inventory.placements().at(loadoutId("molotovs_2"));
    require(inventory.consume(loadoutId("molotovs_2"),1) && inventory.insert(spare,0,pocket) &&
            weapons.storeWeapon(spare,{5,1,3}) && weapons.equip(5) &&
            inventory.setLiquidFill(spare.id(),0),"Could not drain the second carried Molotov");
    weapons.syncAmmo(inventory);
    require(weapons.equipped().loaded==1 && weapons.equip(5,spare.id()) &&
            weapons.equipped().loaded==0 && weapons.equipped().readyAt==3,
        "Draining a stowed bottle must unload only that instance and preserve its cooldown");
    weapons.secondaryTrigger(true,4);
    require(!weapons.fire(7),"An empty Molotov must not launch after charging");
    weapons.secondaryTrigger(false,7);
    viewer::WeaponReload reload;
    require(inventory.setLiquidFill(loadoutId("molotovs_1"),.33f) && reload.begin(weapons,inventory,8) &&
            reload.update(weapons,inventory,100)==1 && inventory.find(spare.id())->liquidFillLitres()==.33f &&
            !inventory.owns(loadoutId("molotovs_1")) && weapons.equipped().loaded==1,
        "A drained bottle must accept one partially filled reserve");
    weapons.secondaryTrigger(true,101);
    require(inventory.setLiquidFill(spare.id(),0),"Could not drain the selected bottle during a charge");
    bool launched=false;
    require(weapons.fireAttempt(104,inventory,[&](float) { launched=true; return true; })==viewer::WeaponFireResult::empty &&
            !launched && weapons.equipped().loaded==0 && !reload.begin(weapons,inventory,105),
        "A charge must recheck the selected bottle before launch even between inventory updates");
}
}
int main() {
    try { liquidReload(); emptiedDuringReload(); drainedCarriedBottles(); std::cout<<"Liquid bottle reload checks passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
