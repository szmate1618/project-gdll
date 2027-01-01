#include "hand_inventory.hpp"
#include "collision_world.hpp"
#include "inventory/pickup_placement.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
void HandInventory::syncLiquidFill(const GroundItems& ground) {
    if (!active() || !groundId_) return;
    const auto prop=ground.prop(*groundId_);
    const auto* entry=prop ? ground.find(*prop) : nullptr;
    if (entry) {
        inventory_.setItemTags(entry->item);
        if (entry->item.inventory().liquidContainer)
            inventory_.setLiquidFill(item_,entry->item.liquidFillLitres());
    }
}
bool HandInventory::begin(const std::string& item, bool crafting) {
    if (active() || inventory_.held()) return false;
    const auto placement = inventory_.placements().find(item);
    if (placement == inventory_.placements().end()) return false;
    if (inventory_.find(item)->inventory().stackable && inventory_.quantity(item)==0) return false;
    const auto access = inventoryAccess(inventory_.layout().at(placement->second.storage),
        inventoryRectangle(*inventory_.find(item), placement->second));
    singleNail_ = crafting && inventory_.find(item)->hasTag("nail");
    if (singleNail_) {
        if (!inventory_.consume(item, 1)) { singleNail_ = false; return false; }
    } else if (!drag_.pickUp(item)) return false;
    item_ = item;
    // Crafting begins at the drawer boundary, where the part must already be
    // visible in the world. Ordinary object handling retains storage access time.
    remaining_ = duration_ = crafting ? 0 : access.seconds;
    return true;
}
void HandInventory::release(PlayerInteraction& interaction, GroundItems& ground, Weapons& weapons) {
    syncLiquidFill(ground);
    if (!active()) { interaction.cancel(); return; }
    const bool thrown = groundId_ && interaction.thrownProp() && interaction.thrownProp() == ground.prop(*groundId_);
    interaction.cancel();
    if (singleNail_) {
        if (groundId_ && ground.prop(*groundId_)) ground.reserve(*groundId_, false);
        else inventory_.setQuantity(item_, inventory_.quantity(item_) + 1);
        singleNail_ = finishWhenRetrieved_ = false;
        item_.clear(); groundId_.reset(); remaining_ = duration_ = 0;
        return;
    }
    if (groundId_) {
        // A removed/broken body cannot consume the reserved inventory item.
        ground.reserve(*groundId_, false);
        if (ground.prop(*groundId_)) {
            const auto item = drag_.held()->item;
            weapons.discardItem(item);
            if (weapons.craftedItem() && weapons.craftedItem()->id()==item) weapons.clearCrafted();
            drag_.release(thrown);
            inventory_.rememberGroundShortcut(item, *groundId_);
        } else drag_.cancel();
    } else drag_.cancel();
    item_.clear(); groundId_.reset(); remaining_ = duration_ = 0; finishWhenRetrieved_ = false;
    weapons.syncAmmo(inventory_);
}
void HandInventory::update(double dt, const Camera& camera, PlayerInteraction& interaction,
    BoxLayer& boxes, GroundItems& ground, Weapons& weapons, const CollisionWorld& collision) {
    if (!active() || !std::isfinite(dt) || dt < 0) return;
    syncLiquidFill(ground);
    if (groundId_) {
        const auto prop = ground.prop(*groundId_);
        if (!prop || !(interaction.heldProp() == prop)) release(interaction, ground, weapons);
        return;
    }
    remaining_ = std::max(0.0, remaining_ - dt);
    if (remaining_ > 0) return;
    const auto center = camera.position() + camera.direction() * .7f;
    if (!collision.lineOfSight(camera.position(), center + camera.direction() * .2f)) {
        release(interaction, ground, weapons); return;
    }
    const auto& item = *inventory_.find(item_);
    if (!singleNail_ && item.inventory().stackable && inventory_.quantity(item.id())==0) {
        release(interaction, ground, weapons); return;
    }
    const auto weapon = weapons.carriedWeapon(item.id());
    groundId_ = singleNail_ ? ground.splitOne(item, center)
                            : ground.place(item, inventory_.quantity(item.id()), weapon, center);
    ground.reserve(*groundId_, true);
    const bool restoreMode = finishWhenRetrieved_ && !interaction.craftingMode();
    if (restoreMode) interaction.setCraftingMode(true,&ground);
    if (!interaction.grip(camera, boxes, *ground.prop(*groundId_))) {
        ground.erase(*groundId_); groundId_.reset();
        release(interaction, ground, weapons);
    } else if (finishWhenRetrieved_) {
        interaction.endCraftingDrag(camera);
        finishCraftingPlacement(interaction, ground, weapons);
    }
    if (restoreMode) interaction.setCraftingMode(false);
}
bool HandInventory::finishCraftingPlacement(PlayerInteraction& interaction, GroundItems& ground, Weapons& weapons) {
    syncLiquidFill(ground);
    if (!active()) return false;
    if (!groundId_) { finishWhenRetrieved_ = true; return false; }
    if (!ground.prop(*groundId_)) { release(interaction, ground, weapons); return false; }
    ground.reserve(*groundId_, false);
    if (!singleNail_) {
        weapons.discardItem(item_);
        if (weapons.craftedItem() && weapons.craftedItem()->id()==item_) weapons.clearCrafted();
        drag_.release();
        inventory_.rememberGroundShortcut(item_, *groundId_);
    }
    item_.clear(); groundId_.reset(); remaining_ = duration_ = 0;
    singleNail_ = finishWhenRetrieved_ = false;
    weapons.syncAmmo(inventory_);
    return true;
}
bool HandInventory::returnReservedItem(PlayerInteraction& interaction, GroundItems& ground, Weapons& weapons) {
    if (singleNail_ && (!inventory_.find(item_) || !inventory_.setQuantity(item_, inventory_.quantity(item_) + 1))) {
        ++rejectedStores_;
        return false;
    }
    interaction.cancel();
    if (groundId_) ground.erase(*groundId_);
    if (!singleNail_) {
        drag_.cancel(); // Restores the exact reserved position and orientation.
        weapons.syncAmmo(inventory_);
    }
    singleNail_ = finishWhenRetrieved_ = false;
    item_.clear(); groundId_.reset(); remaining_ = duration_ = 0;
    return true;
}
void HandInventory::interrupt(PlayerInteraction& interaction, GroundItems& ground, Weapons& weapons) {
    if (!active()) { interaction.cancel(); return; }
    syncLiquidFill(ground);
    if (!returnReservedItem(interaction, ground, weapons)) release(interaction, ground, weapons);
}
bool HandInventory::store(PlayerInteraction& interaction, GroundItems& ground, Weapons& weapons) {
    syncLiquidFill(ground);
    if (interaction.settingGrip()) { interaction.cancel(); return true; }
    if (active() && groundId_ && !(interaction.heldProp() == ground.prop(*groundId_)))
        release(interaction, ground, weapons);
    if (active()) return returnReservedItem(interaction, ground, weapons);
    const auto prop = interaction.heldProp();
    if (!prop) { if (!interaction.craftingMode()) interaction.cancel(); return false; }
    // The existing grip establishes reach even when cursor motion has lifted
    // the item beyond the ground query radius measured from the player feet.
    // Returning a split crafting supply (e.g. a parked nail) to the drawer
    // restores its source stack when possible, even after the preview ended.
    const auto* entry = interaction.craftingMode() ? ground.find(*prop) : nullptr;
    const auto source = entry ? inventory_.placements().find(entry->sourceStack) : inventory_.placements().end();
    const bool restoreStack = source != inventory_.placements().end() &&
        canMergePickup(inventory_, entry->item, entry->quantity, entry->sourceStack);
    const bool stored = restoreStack
        ? ground.takeImpl(entry->id, inventory_, weapons, source->second, prop->center(), true)
        : ground.storeProp(*prop, inventory_, weapons, true);
    if (stored) {
        interaction.cancel();
        return true;
    }
    ++rejectedStores_;
    if (!interaction.craftingMode()) interaction.cancel();
    return false;
}
bool HandInventory::pickUp(PlayerInteraction& interaction, GroundItems& ground, Weapons& weapons,
    const Camera& camera, const CollisionWorld& collision) {
    syncLiquidFill(ground);
    const auto gripped=interaction.heldProp();
    if (gripped) if (const auto* entry=ground.find(*gripped); entry && !entry->item.grips().empty()) {
        if (active()) {
            if (!groundId_ || !(ground.prop(*groundId_)==gripped)) return false;
            auto candidateInventory=inventory_;
            auto candidateWeapons=weapons;
            InventoryDrag candidateDrag(candidateInventory);
            if (!singleNail_ && !candidateDrag.release()) return false;
            if (!ground.equipCrafted(candidateWeapons,candidateInventory,camera,collision,gripped,true)) {
                ++rejectedStores_; return false;
            }
            if (!singleNail_) drag_.release();
            inventory_=std::move(candidateInventory); weapons=std::move(candidateWeapons);
            interaction.cancel();
            item_.clear(); groundId_.reset(); remaining_=duration_=0;
            singleNail_=finishWhenRetrieved_=false;
            return true;
        }
        if (!ground.equipCrafted(weapons,inventory_,camera,collision,gripped)) { ++rejectedStores_; return false; }
        interaction.cancel();
        return true;
    }
    if (active() && singleNail_) return store(interaction, ground, weapons);
    if (active()) {
        const auto prop = interaction.heldProp();
        if (!groundId_ || !prop || !(ground.prop(*groundId_) == prop)) return false;
        auto candidateInventory = inventory_;
        auto candidateWeapons = weapons;
        InventoryDrag candidateDrag(candidateInventory);
        if (!candidateDrag.release()) return false;
        candidateWeapons.discardItem(item_);
        if (!ground.store(*groundId_, candidateInventory, candidateWeapons, prop->center(), true, true)) {
            ++rejectedStores_;
            return false;
        }
        candidateWeapons.equip(weapons.slot(), weapons.equipped().itemId);
        drag_.release();
        inventory_ = std::move(candidateInventory);
        weapons = std::move(candidateWeapons);
        interaction.cancel();
        item_.clear(); groundId_.reset(); remaining_ = duration_ = 0;
        return true;
    }
    if (interaction.grabbing()) {
        const auto prop = interaction.heldProp();
        if (!prop) return false;
        if (!ground.storeProp(*prop,inventory_,weapons,true)) {
            ++rejectedStores_;
            return false;
        }
        interaction.cancel();
        return true;
    }
    return ground.pickUp(weapons, inventory_, camera, collision);
}
bool HandInventory::equip(PlayerInteraction& interaction, GroundItems& ground, Weapons& weapons,
    const Camera& camera, const CollisionWorld& collision, glm::vec3 velocity) {
    const auto prop = interaction.heldProp();
    if (!active()) {
        if (interaction.grabbing() && !prop) return false;
        if (!ground.equip(weapons, inventory_, camera, collision, velocity, prop)) return false;
        interaction.cancel();
        return true;
    }
    if (!groundId_ || !prop || !(ground.prop(*groundId_) == prop)) return false;
    if (const auto* item=inventory_.find(item_); item && item->sprayColor()!=noSprayColor) {
        const auto id=item_;
        if (weapons.reloading() || !pickUp(interaction,ground,weapons,camera,collision)) return false;
        return weapons.equipSpray(*inventory_.find(id));
    }
    if (!weapons.carriedWeapon(item_)) return pickUp(interaction,ground,weapons,camera,collision);
    // Preview ownership stays reserved until a complete equip/swap can succeed.
    // Release only the copied inventory's item while checking the transaction.
    auto candidateInventory = inventory_;
    auto candidateWeapons = weapons;
    InventoryDrag candidateDrag(candidateInventory);
    if (!candidateDrag.release() || !candidateWeapons.discardItem(item_)) return false;
    if (weapons.equipped().itemId == item_)
        candidateWeapons.equip(weapons.state(handlingSlot).owned ? handlingSlot : punchSlot);
    if (!ground.equipImpl(candidateWeapons, candidateInventory, camera, collision, velocity, prop, true)) return false;
    drag_.release();
    inventory_ = std::move(candidateInventory);
    weapons = std::move(candidateWeapons);
    interaction.cancel();
    item_.clear(); groundId_.reset(); remaining_ = duration_ = 0;
    return true;
}
} // namespace viewer
