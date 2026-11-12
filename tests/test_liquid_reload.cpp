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
    require(weapons.fire(0),"Could not empty the throwable slot");
    require(inventory.setLiquidFill("molotovs_1",.33f) && inventory.setLiquidFill("molotovs_2",0),
        "Could not prepare full and empty reserve bottles");
    require(inventory.ammoCount("molotovs")==1,"Empty bottles must not count as fueled Molotov reserves");
    const auto plan=viewer::planWeaponReload(weapons.equipped(),inventory);
    require(plan && plan->source=="molotovs_1","Reload selection must skip the faster-access empty bottle");
    viewer::WeaponReload reload;
    require(reload.begin(weapons,inventory,10) && reload.update(weapons,inventory,100)==1,
        "Could not reload a partially filled reserve bottle");
    require(!inventory.owns("molotovs_1") && inventory.owns("molotovs_2") &&
            std::abs(inventory.find("molotov")->liquidFillLitres()-.33f)<1e-6f && weapons.equipped().loaded==1,
        "Reloading must move the actual fill and consume exactly one whole reserve bottle");
    require(!viewer::planWeaponReload(weapons.equipped(),inventory),"A complete throwable slot must not reload twice");
}
void emptiedDuringReload() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory=viewer::loadPlayerInventory(root);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    require(weapons.equip(5),"Could not equip the Molotov fixture");
    weapons.trigger(true); require(weapons.fire(0),"Could not empty the throwable slot");
    inventory.setLiquidFill("molotovs_2",0);
    viewer::WeaponReload reload;
    require(reload.begin(weapons,inventory,10) && inventory.setLiquidFill("molotovs_1",0),
        "Could not prepare an emptied pending reserve");
    require(reload.update(weapons,inventory,100)==0 && inventory.owns("molotovs_1") && weapons.equipped().loaded==0,
        "A reserve emptied before completion must not create fuel or consume its empty container");
}
}
int main() {
    try { liquidReload(); emptiedDuringReload(); std::cout<<"Liquid bottle reload checks passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
