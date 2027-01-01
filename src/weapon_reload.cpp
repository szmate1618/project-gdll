#include "weapon_reload.hpp"
#include "inventory/inventory_access.hpp"
#include "inventory/player_inventory.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
static std::optional<WeaponReloadPlan> planReload(const WeaponState& weapon, const PlayerInventory& inventory,
                                                 bool backpackOnly) {
    const int missing = weapon.config.magazineCapacity - weapon.loaded;
    if (!weapon.owned || missing <= 0) return std::nullopt;
    struct Source { ItemId id{}; int quantity; double access; };
    std::optional<Source> best;
    for (const auto& [id, item] : inventory.items()) {
        if (item.inventory().type != "ammo" || item.inventory().ammoType != weapon.config.ammoType) continue;
        if (item.inventory().liquidContainer && item.liquidFillLitres()<=0) continue;
        const int quantity = inventory.quantity(id);
        const auto location = inventory.locationOf(id);
        if (quantity <= 0 || !location || !location->placement) continue;
        const auto& placement = *location->placement;
        if (backpackOnly && readyAccessStorage(placement.storage)) continue;
        const auto& container = inventory.layout().at(placement.storage);
        const double access = inventoryAccess(container, inventoryRectangle(item, placement)).seconds;
        if (!std::isfinite(access)) continue;
        const bool enough = quantity >= missing;
        const bool bestEnough = best && best->quantity >= missing;
        if (!best || access < best->access || (access == best->access &&
            ((enough && !bestEnough) || (enough == bestEnough &&
                (enough ? quantity < best->quantity : quantity > best->quantity)))))
            best = Source{id, quantity, access};
    }
    if (!best) return std::nullopt;
    const double duration = weapon.config.reloadTimeSeconds + best->access;
    return WeaponReloadPlan{best->id, std::min(missing, best->quantity), duration};
}
std::optional<WeaponReloadPlan> planWeaponReload(const WeaponState& weapon, const PlayerInventory& inventory) {
    return planReload(weapon, inventory, false);
}

bool WeaponReload::begin(Weapons& weapons, const PlayerInventory& inventory, double seconds) {
    if (pending_ || weapons.reloading_ || !std::isfinite(seconds)) return false;
    const auto plan = planWeaponReload(weapons.equipped(), inventory);
    if (!plan || !std::isfinite(seconds + plan->duration)) return false;
    pending_ = Pending{weapons.slot(), plan->source, plan->rounds, seconds + plan->duration, plan->duration};
    weapons.reloading_ = true;
    weapons.cancelTrigger();
    return true;
}

void WeaponReload::replaceThrownGrenade(Weapons& weapons, PlayerInventory& inventory, double seconds) {
    const auto slot = weapons.slot();
    const auto spent = weapons.equipped().itemId;
    const auto cooldown = weapons.equipped().readyAt;
    ItemId next = 0;
    double access = 0;
    for (const auto& [id, spare] : weapons.spares_) {
        if (spare.slot != slot) continue;
        const auto location = inventory.locationOf(id);
        if (!location || !location->placement) continue;
        const auto& placement = *location->placement;
        const auto& container = inventory.layout().at(placement.storage);
        const auto rectangle = inventoryRectangle(*inventory.find(id), placement);
        const double time = inventoryAccess(container, rectangle, spent).seconds;
        if (std::isfinite(time) && (!next || time < access)) {
            next = id;
            access = time;
        }
    }
    if (!inventory.consumeGrenade(spent, next) || !weapons.discardItem(spent))
        throw std::logic_error("Lost the selected grenade during launch");
    weapons.syncAmmo(inventory);
    if (!next) {
        // Campaign operators have fists but no dedicated handling slot.
        weapons.equip(weapons.state(handlingSlot).owned ? handlingSlot : punchSlot);
        return;
    }
    if (!weapons.equip(slot, next)) throw std::logic_error("Lost the replacement grenade");
    auto& grenade = weapons.weapons_[slot];
    const double duration = grenade.config.reloadTimeSeconds + access;
    grenade.readyAt = std::max({grenade.readyAt, cooldown, seconds + duration});
    pending_ = Pending{slot, next, 1, seconds + duration, duration};
    weapons.reloading_ = true;
}

void WeaponReload::cancel(Weapons& weapons) {
    if (!pending_) return;
    weapons.reloading_ = false;
    pending_.reset();
}

static int loadRounds(WeaponState& weapon, PlayerInventory& inventory, ItemId id, int requested) {
    const auto* source = inventory.find(id);
    if (!source || source->inventory().type != "ammo" || source->inventory().ammoType != weapon.config.ammoType) return 0;
    std::optional<float> liquidFill;
    if (source->inventory().liquidContainer) {
        liquidFill=source->liquidFillLitres();
        const auto* destination=inventory.find(weapon.itemId);
        if (*liquidFill<=0 || !destination || !destination->inventory().liquidContainer ||
            *liquidFill>destination->inventory().liquidContainer->capacityLitres) return 0;
    }
    const int rounds = std::min({requested, inventory.quantity(id),
        weapon.config.magazineCapacity - weapon.loaded});
    if (rounds <= 0 || !inventory.consume(id, rounds)) return 0;
    if (liquidFill) inventory.setLiquidFill(weapon.itemId,*liquidFill);
    weapon.loaded += rounds;
    return rounds;
}

int WeaponReload::update(Weapons& weapons, PlayerInventory& inventory, double seconds) {
    if (!pending_) return 0;
    weapons.cancelTrigger(); // Clicks held during loading cannot fire at completion.
    if (!std::isfinite(seconds) || seconds < pending_->readyAt) return 0;
    const auto operation = *pending_;
    pending_.reset();
    weapons.reloading_ = false;
    if (weapons.slot() != operation.slot || !weapons.equipped().owned) return 0;
    auto& weapon = weapons.weapons_[operation.slot];
    if (weapon.config.isHEGrenade())
        return weapon.itemId == operation.source && inventory.owns(operation.source) ? 1 : 0;
    const int rounds = loadRounds(weapon, inventory, operation.source, operation.rounds);
    if (rounds > 0) weapons.syncAmmo(inventory);
    return rounds;
}

void Weapons::replenishReadyAccess(PlayerInventory& inventory) {
    if (inventory.held() || !inventory.storage().backpack) return;
    // Refill an empty Molotov first. Complete HE grenades move intact with
    // the other ready-access items below.
    const auto replenish = [&](WeaponState& weapon) {
        if (!weapon.owned || !weapon.config.grenade || weapon.loaded) return;
        const auto location = inventory.locationOf(weapon.itemId);
        if (!location || !location->placement || !readyAccessStorage(location->placement->storage)) return;
        if (const auto plan = planReload(weapon, inventory, true))
            loadRounds(weapon, inventory, plan->source, plan->rounds);
    };
    for (auto& weapon : weapons_) replenish(weapon);
    for (auto& [id, spare] : spares_) {
        if (!weapons_[spare.slot].config.grenade || spare.loaded) continue;
        auto weapon = weapons_[spare.slot];
        weapon.itemId = id;
        weapon.loaded = spare.loaded;
        replenish(weapon);
        spare.loaded = weapon.loaded;
    }
    inventory.replenishReadyAccess();
    syncAmmo(inventory);
}

double WeaponReload::remaining(double seconds) const {
    return pending_ ? std::max(0.0, pending_->readyAt - seconds) : 0;
}
} // namespace viewer
