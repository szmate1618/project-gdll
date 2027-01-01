#include "ground_items.hpp"
#include "inventory/pickup_placement.hpp"
#include "weapon_switch.hpp"
#include "object_interaction.hpp"
#include "camera.hpp"
#include "collision_world.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
bool GroundItems::shortcutReach(std::size_t index, const Camera& camera, const CollisionWorld& collision) const {
    if (pending(entries_[index].id) || reserved_.count(entries_[index].id) || grabbed(index)) return false;
    const auto pose = bodies_.pose(index);
    const auto local = glm::inverse(pose.rotation) * (camera.position() - pose.center);
    const auto point = pose.center + pose.rotation * glm::clamp(local, -pose.halfExtents, pose.halfExtents);
    const auto delta = point - camera.position();
    const float distance = glm::length(delta);
    return std::isfinite(distance) && (distance < .001f || distance <= ObjectInteraction::rayReach(delta / distance)) &&
        collision.lineOfSight(camera.position(), point);
}
std::optional<GroundWeaponShortcut> GroundItems::shortcutWeapon(std::size_t slot, const PlayerInventory& inventory,
    const Camera& camera, const CollisionWorld& collision, const std::string& item) const {
    if ((slot >= weaponIds.size() && slot != craftedSlot && !spraySlot(slot)) || inventory.held()) return {};
    std::string id = item;
    if (slot < weaponIds.size() && id.empty()) {
        // A slot-only request can retrieve a single bound copy unambiguously.
        for (const auto& [key, bound] : inventory.shortcutItems()) {
            if (!inventory.shortcutGround(key) || nativeWeaponSlot(bound) != slot) continue;
            if (!id.empty()) return {};
            id = key;
        }
    }
    if (std::find(inventory.hotbar().begin(), inventory.hotbar().end(), id) == inventory.hotbar().end()) return {};
    const auto boundGround = inventory.shortcutGround(id);
    if (!boundGround) return {};
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const auto& entry = entries_[i];
        if (entry.id != boundGround || entry.item.id() != id || !shortcutReach(i, camera, collision)) continue;
        if (spraySlot(slot)) {
            if (firstSpraySlot+entry.item.sprayColor()!=slot) continue;
        } else if (slot == craftedSlot ? !entry.item.crafted() : !entry.weapon || entry.weapon->slot != slot) continue;
        if (const auto destination = pickupPlacement(inventory, entry.item, entry.quantity))
            return GroundWeaponShortcut{entry, *destination};
    }
    return {};
}
bool GroundItems::takeShortcutWeapon(std::uint64_t id, PlayerInventory& inventory, Weapons& weapons,
    const ItemPlacement& destination, const Camera& camera, const CollisionWorld& collision) {
    const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const auto& entry) { return entry.id == id; });
    if (found == entries_.end() || (!found->weapon && !found->item.crafted() && found->item.sprayColor()==noSprayColor) ||
        !shortcutReach(std::size_t(found - entries_.begin()), camera, collision)) return false;
    // Reach was checked against the normal interaction envelope above. The
    // storage acquisition API also accepts a validated physical grip origin.
    return take(id, inventory, weapons, destination, bodies_.pose(std::size_t(found - entries_.begin())).center);
}
bool WeaponSwitch::begin(Weapons& weapons, PlayerInventory& inventory, GroundItems& ground, const Camera& camera,
    const CollisionWorld& collision, std::size_t target, double seconds, const std::string& item) {
    if (begin(weapons, inventory, target, seconds, item)) return true;
    if (pending_ || inventory.held() || weapons.reloading() || !std::isfinite(seconds)) return false;
    const auto pickup = ground.shortcutWeapon(target, inventory, camera, collision, item);
    if (!pickup) return false;
    auto candidate = inventory;
    if (!candidate.insert(pickup->entry.item, pickup->entry.quantity, pickup->destination)) return false;
    auto candidateWeapons = weapons;
    if (pickup->entry.weapon && !candidateWeapons.storeWeapon(pickup->entry.item, *pickup->entry.weapon)) return false;
    auto candidateSwitch = *this;
    if (!candidateSwitch.begin(candidateWeapons, candidate, target, seconds, pickup->entry.item.id())) return false;
    // Acquire at confirmation. The world item cannot be stolen during the draw,
    // and moving away after this reach check never cancels an accepted switch.
    if (!ground.takeShortcutWeapon(pickup->entry.id, inventory, weapons, pickup->destination, camera, collision)) return false;
    pending_ = std::move(candidateSwitch.pending_);
    weapons.cancelTrigger();
    return true;
}
}
