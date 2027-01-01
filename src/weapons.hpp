#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include <optional>
#include <cstdint>
#include "weapon_config.hpp"
#include "sword_melee.hpp"
#include "player_punch.hpp"
#include "inventory/item.hpp"

namespace viewer {
class PlayerInventory;
struct PlayerExertion;
class WeaponReload;
inline constexpr std::array<const char*, 7> weaponIds{"pistol", "submachine_gun", "shotgun", "sniper", "he_grenade", "molotov", "stake"};
inline bool isHuntingKnife(const Item* item) {
    return item && item->prototype() == "hunting_knife";
}
inline bool isKnife(const Item* item) {
    if (!item) return false;
    const auto& id = item->prototype();
    return isHuntingKnife(item) || id == "knife" || id == "paring_knife" || id == "utility_knife";
}
std::optional<std::size_t> nativeWeaponSlot(const Item& item);
constexpr std::size_t stakeSlot = 6;
constexpr std::size_t handlingSlot = weaponIds.size() + 1;
constexpr std::size_t punchSlot = weaponIds.size(); // Equipment ID; hotbar positions are independent.
constexpr std::size_t swordSlot = weaponIds.size() + 2;
constexpr std::size_t axeSlot = swordSlot + 1;
constexpr std::size_t craftedSlot = axeSlot + 1;
constexpr std::size_t kickSlot = craftedSlot + 1;
constexpr std::size_t firstSpraySlot = kickSlot + 1;
constexpr std::size_t equipmentSlotCount = firstSpraySlot + sprayColors.size();
inline bool spraySlot(std::size_t slot) { return slot>=firstSpraySlot && slot<equipmentSlotCount; }
inline bool unarmedSlot(std::size_t slot) { return slot == punchSlot || slot == kickSlot; }
inline MeleeGuard meleeGuard(std::size_t slot, const Item* item = nullptr) {
    if (slot == axeSlot) return MeleeGuard::Axe;
    if (isHuntingKnife(item)) return MeleeGuard::HuntingKnife;
    return isKnife(item) ? MeleeGuard::Knife : MeleeGuard::Sword;
}
inline bool directionalMeleeSlot(std::size_t slot) { return slot == swordSlot || slot == axeSlot || slot == craftedSlot; }
// Slots 0..6 are fixed weapon types. Ammo counts use rounds (shotgun shells),
// not pellets. Configuration and starting inventory are read once at startup.
struct WeaponState {
    WeaponConfig config;
    bool owned = false;
    int loaded = 0, reserve = 0; // Display cache of ammo or other intact HE grenades.
    double readyAt = 0;
    ItemId itemId{}; // Selected inventory instance for this type. Empty for skills.
};
enum class WeaponFireResult { none, fired, empty };
// A transferable weapon carries its magazine and cooldown. Reserve ammo stays
// in the player's inventory; definitions remain shared by the fixed slot ID.
struct WeaponItem {
    std::size_t slot = 0;
    int loaded = 0;
    double readyAt = 0;
};

class Weapons {
public:
    Weapons(const std::filesystem::path& definitions, const std::filesystem::path& inventory, bool enableMelee = false);
    bool equip(std::size_t slot, ItemId itemId = {});
    // Restricted sessions start on this slot and may retain a second unarmed action.
    void retainOnly(std::size_t slot, std::optional<std::size_t> alternate = {});
    std::size_t slot() const { return slot_; }
    const WeaponState& equipped() const { return weapons_[slot_]; }
    const WeaponState& state(std::size_t slot) const { return weapons_.at(slot); }
    void trigger(bool held);
    bool takeSprayInput() {
        if (!spraySlot(slot_)) return false;
        const bool open=held_ || pressed_;
        pressed_=false;
        return open;
    }
    bool equipSpray(const Item& can);
    void dragPunch(glm::vec2 pixels);
    bool draggingPunch() const { return punchDrag_.held(); }
    PunchStyle punchStyle() const { return punchStyle_; }
    SwordMelee& sword() { return sword_; }
    const SwordMelee& sword() const { return sword_; }
    // Directional tools share drag and recovery; combat owns contact policy.
    SwordMelee& axe() { return axe_; }
    const SwordMelee& axe() const { return axe_; }
    SwordMelee& craftedMelee() { return crafted_; }
    const SwordMelee& craftedMelee() const { return crafted_; }
    SwordMelee& directionalMelee() { return slot_ == craftedSlot ? crafted_ : slot_ == axeSlot ? axe_ : sword_; }
    const SwordMelee& directionalMelee() const { return slot_ == craftedSlot ? crafted_ : slot_ == axeSlot ? axe_ : sword_; }
    // Inventory owns the item. Cache its combat model only while selected.
    bool equipCrafted(const PlayerInventory& inventory, ItemId id);
    const Item* craftedItem() const { return craftedItem_ ? &*craftedItem_ : nullptr; }
    const Item* meleeItem() const;
    const Item& axeItem() const { return *meleeItems_[1]; }
    // Physical movement load applies throughout an active directional swing.
    // The pose overload also supports locally predicted multiplayer animation.
    float swingMovementScale(double seconds) const;
    float swingMovementScale(const SwordPose& pose) const;
    // Visual replicas may receive the active model without an inventory snapshot.
    // Refreshing it must not restart an active swing.
    void synchronizeCrafted(const Item& item);
    // Grenades: tap (<= 0.2 s) drops; hold charges linearly to an automatic
    // full-power throw at 2 s. Uses the same simulation clock as fireAttempt.
    void secondaryTrigger(bool held, double seconds);
    bool aiming() const { return aiming_; }
    void setMeleeStrength(float upperBodyMuscleMass);
    // Advances either the authority's or the local preview's gesture clock.
    // Returns the stamina charge only on the step that accepts an attack.
    float updateCraftedAttack(SwordMelee& gesture, double seconds, float waterSpeed,
                              const PlayerExertion& exertion, std::uint32_t seed) const;
    // Launch fraction for the last successful fireAttempt (primary always 1).
    float grenadeThrowPower() const { return grenadeThrowPower_; }
    // Hotbar selection consumes primary input while secondary actions stay usable.
    void cancelPrimaryTrigger();
    void cancelTrigger();
    // One firing opportunity per frame, with no burst of overdue shots after a
    // stall. Semi-automatic clicks during cooldown are discarded, not queued.
    bool fire(double seconds);
    // Empty triggers report once per hold, after the normal shot cooldown.
    // An optional action must accept before ammo/cooldown are committed. It
    // runs only for an eligible trigger and must not change this Weapons object.
    // A rejected semi-automatic press is consumed, not queued.
    WeaponFireResult fireAttempt(double seconds, const std::function<bool()>& accept = {});
    // The callback receives launch power and the selected throwable's mass in
    // kg (zero for other actions). Only an accepted throw consumes the item.
    WeaponFireResult fireAttempt(double seconds, PlayerInventory& inventory, WeaponReload& reload,
                                 const std::function<bool(float power, float massKg)>& accept = {});
    void synchronizeOwnership(const PlayerInventory& inventory, std::size_t equipped, int loaded,
        ItemId equippedItem = {}, const std::map<ItemId, WeaponItem>& magazines = {});
    void syncAmmo(const PlayerInventory& inventory);
    // Top up ready throwables and supplies from the backpack at the end of sleep.
    void replenishReadyAccess(PlayerInventory& inventory);
    bool reloading() const { return reloading_; }
    std::optional<WeaponItem> discard();
    std::optional<WeaponItem> discard(std::size_t slot);
    // Inventory transfers address an exact instance and never change selection on pickup.
    bool storeWeapon(const Item& item, WeaponItem weapon);
    std::optional<WeaponItem> carriedWeapon(ItemId id) const;
    std::optional<WeaponItem> discardItem(ItemId id);
    std::string status() const;
private:
    friend class WeaponReload;
    WeaponFireResult tryFire(double seconds, const std::function<bool(float)>& accept);
    void updateCraftedRates();
    void clearCrafted();
    std::array<WeaponState, equipmentSlotCount> weapons_;
    // Each native slot keeps one selected magazine. Only additional copies
    // need separate storage, keyed by their inventory instance ID.
    std::map<ItemId, WeaponItem> spares_;
    SwordMelee sword_, axe_, crafted_;
    std::optional<Item> craftedItem_;
    std::array<std::optional<Item>,2> meleeItems_; // Immutable sword/axe physical definitions.
    std::array<float,3> swingMovementScales_{{1,1,1}}; // Sword, axe, crafted; derived when definitions change.
    std::size_t slot_ = 0;
    bool held_ = false, pressed_ = false;
    PunchDrag punchDrag_;
    PunchStyle punchStyle_ = PunchStyle::straight;
    bool emptyClicked_ = false;
    bool reloading_ = false;
    bool secondaryHeld_ = false; // Survives cancellation until a physical release.
    bool aiming_ = false;
    std::optional<double> grenadeChargeAt_;
    std::optional<float> pendingGrenadePower_;
    float grenadeThrowPower_ = 1;
    float meleeStrength_ = 1;
    float baseCraftedSwingRate_ = 1; // Grip and inertia only, computed on equip.
    float craftedSwingCost_ = 0, craftedThrustCost_ = 0;
};

// Deterministic cone pattern, including a centered pellet. Each direction uses
// the existing zombie hit query; geometry/physics stay outside this module.
std::vector<glm::vec3> weaponShotDirections(const WeaponConfig& config, glm::vec3 forward);
// Thrown grenades leave the hand until another grenade is loaded and ready.
// Firearms retain their held model during cooldown and when empty.
bool weaponViewVisible(const WeaponConfig& config, std::uint32_t loaded, bool coolingDown);
} // namespace viewer
