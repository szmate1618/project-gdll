#include "weapon_switch.hpp"
#include "inventory/inventory_access.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
std::optional<WeaponSwitchTiming> switchTiming(const PlayerInventory& inventory,
    const WeaponConfig& oldWeapon, const WeaponConfig& newWeapon, const std::string& oldId, const std::string& newId) {
    if (oldId == newId) return WeaponSwitchTiming{};
    struct Access { const StorageGrid* grid = nullptr; InventoryAccessScores scores; };
    const auto access = [&](const std::string& id, const std::string& partner) -> std::optional<Access> {
        const auto location = inventory.locationOf(id);
        if (!location && (id == "punch" || id == "kick" || id == "object_handling" ||
            id == "sword" || id == "axe" || id == "crafted")) return Access{};
        if (!location || !location->placement) return {};
        const auto& container = inventory.layout().at(location->placement->storage);
        const auto rectangle = inventoryRectangle(*inventory.find(id), *location->placement);
        return Access{&container.grid, inventoryAccess(container, rectangle, partner).scores};
    };
    auto oldAccess = access(oldId, newId), newAccess = access(newId, oldId);
    if (!oldAccess || !newAccess) return {};
    return WeaponSwitchTiming{oldWeapon.drawTimeSeconds,
        inventoryTransferSeconds(oldAccess->grid, oldAccess->scores, newAccess->grid, newAccess->scores),
        newWeapon.drawTimeSeconds};
}
} // namespace
std::optional<WeaponSwitchTiming> weaponSwitchTiming(const PlayerInventory& inventory,
    const WeaponConfig& oldWeapon, const WeaponConfig& newWeapon) {
    return switchTiming(inventory, oldWeapon, newWeapon, oldWeapon.id, newWeapon.id);
}
bool WeaponSwitch::begin(Weapons& weapons, const PlayerInventory& inventory, std::size_t target, double seconds,
    const std::string& item) {
    if (pending_ || inventory.held() || weapons.reloading() || target >= equipmentSlotCount || !std::isfinite(seconds))
        return false;
    const auto& from = weapons.equipped();
    const auto& to = weapons.state(target);
    const auto& id = item.empty() ? to.itemId : item;
    if (target == weapons.slot() && id == from.itemId) return false;
    const bool storedGrip = target == craftedSlot && !item.empty() && inventory.owns(id);
    if (spraySlot(target)) {
        const auto* can=inventory.find(id);
        if (!can || firstSpraySlot+can->sprayColor()!=target) return false;
    } else if (storedGrip) {
        const auto* stored = inventory.find(id);
        if (!stored || !stored->crafted() || stored->inventory().model.parts.empty()) return false;
        // Never overwrite an item whose only owner is the hand slot.
        if (to.owned && to.itemId != id && !inventory.owns(to.itemId)) return false;
    } else if (target < weaponIds.size()) {
        const auto carried = weapons.carriedWeapon(id);
        if (!carried || carried->slot != target) return false;
    } else if (!to.owned || to.itemId != id) return false; // Skills or the exact gripped item retained outside storage.

    // Both access scores use the actual reserved footprints, even between
    // two copies with the same gameplay definition.
    const auto& oldId = inventory.owns(from.itemId) ? from.itemId : from.config.id;
    const auto& newId = inventory.owns(id) ? id : to.config.id;
    const auto timing = switchTiming(inventory, from.config, to.config, oldId, newId);
    if (!timing || !std::isfinite(seconds + timing->total())) return false;
    pending_ = Pending{weapons.slot(), target, seconds + timing->total(), *timing, from.itemId, id, storedGrip};
    weapons.cancelTrigger();
    return true;
}
bool WeaponSwitch::update(Weapons& weapons, const PlayerInventory& inventory, double seconds) {
    if (!pending_) return false;
    // A second copy can keep the slot owned after the requested item was dropped.
    const auto& to = weapons.state(pending_->to);
    bool targetPresent = to.owned && to.itemId == pending_->toItem;
    if (spraySlot(pending_->to)) {
        const auto* can=inventory.find(pending_->toItem);
        targetPresent=can && firstSpraySlot+can->sprayColor()==pending_->to;
    } else if (pending_->storedGrip) {
        targetPresent = inventory.owns(pending_->toItem);
    } else if (!targetPresent && pending_->to < weaponIds.size()) {
        const auto spare = weapons.carriedWeapon(pending_->toItem);
        targetPresent = spare && spare->slot == pending_->to;
    }
    if (weapons.slot() != pending_->from || weapons.equipped().itemId != pending_->fromItem ||
        !weapons.equipped().owned || !targetPresent) {
        pending_.reset(); return false;
    }
    weapons.cancelTrigger(); // Held clicks during the transition cannot fire at completion.
    if (!std::isfinite(seconds) || seconds < pending_->readyAt) return false;
    const auto target = std::move(*pending_);
    pending_.reset();
    if (spraySlot(target.to)) return weapons.equipSpray(*inventory.find(target.toItem));
    if (target.storedGrip) {
        const auto* item = inventory.find(target.toItem);
        return item && weapons.equipCrafted(*item);
    }
    return weapons.equip(target.to, target.toItem);
}
double WeaponSwitch::remaining(double seconds) const {
    return pending_ ? std::max(0.0, pending_->readyAt - seconds) : 0;
}
} // namespace viewer
