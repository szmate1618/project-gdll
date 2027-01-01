#include "weapons.hpp"
#include "weapon_reload.hpp"
#include "inventory/loadout_keys.hpp"
#include "player_kick.hpp"
#include "throw_charge.hpp"
#include "crafted_swing.hpp"
#include "melee_thrust.hpp"
#include "melee_strain.hpp"
#include "player_attributes.hpp"
#include "melee_grip.hpp"
#include "swing_movement.hpp"
#include "inventory/item_config.hpp"
#include "inventory/item_mass.hpp"
#include "inventory/player_inventory.hpp"

#include <toml++/toml.hpp>
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace viewer {
namespace {
constexpr auto ids = weaponIds;

bool isMolotov(const WeaponConfig& config) {
    return config.grenade && config.grenade->kind == GrenadeKind::molotov;
}

// Pouring out the fuel leaves a physical bottle that cannot be thrown as a Molotov.
void unloadDrainedBottle(const PlayerInventory& inventory, ItemId id, int& loaded) {
    if (!loaded) return;
    const auto* bottle = inventory.find(id);
    if (!bottle || bottle->liquidFillLitres() <= 0) loaded = 0;
}

template<class T>
T required(const toml::table& table, const std::string& key, const std::filesystem::path& path) {
    const auto value = table[key].value<T>();
    if (!value) throw std::runtime_error(path.string() + ": missing or invalid " + key);
    return *value;
}
int count(const toml::table& table, const std::string& key, const std::filesystem::path& path) {
    const auto value = required<std::int64_t>(table, key, path);
    if (value < 0 || value > std::numeric_limits<int>::max())
        throw std::runtime_error(path.string() + ": " + key + " must be a nonnegative round count");
    return static_cast<int>(value);
}
} // namespace

std::optional<std::size_t> nativeWeaponSlot(const Item& item) {
    if (item.inventory().type != "weapon") return {};
    const auto it = std::find(weaponIds.begin(), weaponIds.end(), item.gameplay().id);
    if (it == weaponIds.end()) return {};
    return static_cast<std::size_t>(it - weaponIds.begin());
}

Weapons::Weapons(const std::filesystem::path& definitions, const std::filesystem::path& inventory, bool enableMelee) {
    for (std::size_t i=0;i<sprayColors.size();++i) {
        auto& config=weapons_[firstSpraySlot+i].config;
        config.id=sprayColors[i].id;
        config.name=sprayColors[i].name;
        config.ammoPerShot=config.magazineCapacity=0;
        config.drawTimeSeconds=.15;
    }
    auto& handling = weapons_[handlingSlot];
    handling.owned = true;
    handling.config.id = "object_handling"; handling.config.name = "Object handling";
    handling.config.ammoPerShot = 0; handling.config.magazineCapacity = 0;
    auto& punch = weapons_[punchSlot];
    punch.owned = enableMelee;
    punch.config.id = "punch"; punch.config.name = "Fists";
    punch.config.ammoPerShot = 0; punch.config.magazineCapacity = 0;
    punch.config.shotIntervalSeconds = punchCooldown;
    auto& kick = weapons_[kickSlot];
    kick.owned = enableMelee;
    kick.config.id = "kick"; kick.config.name = "Kick";
    kick.config.ammoPerShot = 0; kick.config.magazineCapacity = 0;
    kick.config.shotIntervalSeconds = kickCooldownSeconds;
    auto& sword = weapons_[swordSlot];
    sword.owned = enableMelee;
    meleeItems_[0] = loadItem(definitions, "sword");
    sword.config = meleeItems_[0]->gameplay();
    auto& axe = weapons_[axeSlot];
    axe.owned = enableMelee;
    meleeItems_[1] = loadItem(definitions, "axe");
    axe.config = meleeItems_[1]->gameplay();
    // Configured legacy tools may omit the optional physical primitives.
    for (std::size_t index = 0; index < meleeItems_.size(); ++index) {
        const auto& model = meleeItems_[index]->inventory().model;
        if (!model.parts.empty())
            swingMovementScales_[index] = viewer::swingMovementScale(craftedSwingProperties(model, modelYMeleeGrip()).inertiaKgM2);
    }
    weapons_[craftedSlot].config = axe.config;
    weapons_[craftedSlot].config.id = "crafted";
    weapons_[craftedSlot].config.name = "Crafted item";
    const auto table = toml::parse_file(inventory.u8string());
    const auto keys = loadoutKeys(table);
    const auto* guns = table["weapons"].as_table();
    const auto* ammo = table["ammo"].as_table();
    if (!guns || !ammo) throw std::runtime_error(inventory.string() + ": expected [weapons] and [ammo] tables");
    const auto selected = required<std::string>(table, "equipped", inventory);
    // Initialize the display cache through actual item definitions; descriptor
    // IDs need not equal weapon ammo types. Runtime counts come from syncAmmo.
    std::map<std::string, int> initialAmmo;
    std::map<std::string, ItemInventoryConfig> ammoDefinitions;
    for (const auto& [key, node] : *ammo) {
        const auto* stack = node.as_table();
        if (!stack) throw std::runtime_error(inventory.string() + ": ammo." + std::string(key.str()) + " must be an item stack table");
        const auto item = required<std::string>(*stack, "item", inventory);
        const auto quantity = count(*stack, "quantity", inventory);
        auto definition = ammoDefinitions.find(item);
        if (definition == ammoDefinitions.end())
            definition = ammoDefinitions.emplace(item, loadItem(definitions.parent_path() / "ammo", item).inventory()).first;
        if (definition->second.type != "ammo" || quantity > definition->second.maxStack)
            throw std::runtime_error(inventory.string() + ": invalid ammo item or quantity for " + item);
        auto& total = initialAmmo[definition->second.ammoType];
        if (quantity > std::numeric_limits<int>::max() - total)
            throw std::runtime_error(inventory.string() + ": invalid or excessive ammo stack quantity");
        total += quantity;
    }
    std::set<std::string> ammoTypes;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        auto& weapon = weapons_[i];
        weapon.config = loadWeaponConfig(definitions / (std::string(ids[i]) + ".gameplay.toml"), ids[i]);
        if (!ammoTypes.insert(weapon.config.ammoType).second)
            throw std::runtime_error("Prototype weapons require separate ammo_type values");
        if (weapon.config.grenade && initialAmmo.count(weapon.config.ammoType))
            throw std::runtime_error(inventory.string() + ": grenades must be individual weapons");
        weapon.reserve = initialAmmo[weapon.config.ammoType];
    }
    for (const auto& [key, value] : *guns) {
        const std::string name(key.str());
        const auto entry = loadoutWeapon(name, value);
        const auto found = std::find(ids.begin(), ids.end(), entry.prototype);
        if (found == ids.end()) throw std::runtime_error(inventory.string() + ": unknown weapon " + entry.prototype);
        const auto slot = static_cast<std::size_t>(found - ids.begin());
        auto& weapon = weapons_[slot];
        if (!weapon.config.validLoad(entry.loaded))
            throw std::runtime_error(inventory.string() + ": invalid loaded rounds for " + name);
        if (weapon.owned) {
            spares_.emplace(keys.at(name), WeaponItem{slot, entry.loaded, 0});
            if (weapon.config.grenade) weapon.reserve += entry.loaded;
        } else {
            weapon.owned = true;
            weapon.itemId = keys.at(name);
            weapon.loaded = entry.loaded;
        }
    }
    const auto chosen = guns->contains(selected) ? carriedWeapon(keys.at(selected)) : std::nullopt;
    if (!chosen || !equip(chosen->slot, keys.at(selected)))
        throw std::runtime_error(inventory.string() + ": equipped must name an owned weapon");
    setMeleeStrength(meleeStrength_);
}

void Weapons::retainOnly(std::size_t slot, std::optional<std::size_t> alternate) {
    if (slot>=weapons_.size() || !weapons_[slot].owned) throw std::invalid_argument("Loadout slot is not owned");
    cancelTrigger();
    for (std::size_t i=0;i<weapons_.size();++i) if (i!=slot && i!=alternate) {
        weapons_[i].owned=false; weapons_[i].loaded=weapons_[i].reserve=0;
        weapons_[i].itemId = 0;
    }
    spares_.clear();
    slot_=slot;
    if (slot != craftedSlot && craftedItem_) clearCrafted();
}
bool Weapons::equip(std::size_t slot, ItemId itemId) {
    if (reloading_ || slot >= weapons_.size() || !weapons_[slot].owned) return false;
    auto& weapon = weapons_[slot];
    if (itemId && itemId != weapon.itemId) {
        const auto spare = spares_.find(itemId);
        if (spare == spares_.end() || spare->second.slot != slot) return false;
        if (weapon.config.grenade) weapon.reserve += weapon.loaded - spare->second.loaded;
        spares_.emplace(weapon.itemId, WeaponItem{slot, weapon.loaded, weapon.readyAt});
        weapon.itemId = spare->first;
        weapon.loaded = spare->second.loaded;
        weapon.readyAt = spare->second.readyAt;
        spares_.erase(spare);
    }
    slot_ = slot;
    if (slot != craftedSlot && craftedItem_) clearCrafted();
    cancelTrigger();
    return true;
}
bool Weapons::equipSpray(const Item& can) {
    const auto slot=firstSpraySlot+can.sprayColor();
    if (reloading_ || !can.id() || !spraySlot(slot)) return false;
    auto& state=weapons_[slot];
    state.itemId=can.id();
    state.owned=true;
    return equip(slot);
}
bool Weapons::equipCrafted(const PlayerInventory& inventory, ItemId id) {
    const auto* item = inventory.find(id);
    if (reloading_ || !item || !item->crafted() || item->inventory().model.parts.empty()) return false;
    synchronizeCrafted(*item);
    return equip(craftedSlot);
}
const Item* Weapons::meleeItem() const {
    if (slot_ == craftedSlot) return craftedItem();
    if (slot_ == swordSlot) return &*meleeItems_[0];
    if (slot_ == axeSlot) return &*meleeItems_[1];
    return nullptr;
}
float Weapons::swingMovementScale(double seconds) const {
    return swingMovementScale(directionalMelee().pose(seconds));
}
float Weapons::swingMovementScale(const SwordPose& pose) const {
    if (!directionalMeleeSlot(slot_) || !(pose.elapsed >= 0 && pose.elapsed < swordDurationSeconds)) return 1;
    return swingMovementScales_[slot_ - swordSlot];
}
void Weapons::synchronizeCrafted(const Item& item) {
    if (!item.id() || !item.crafted() || item.inventory().model.parts.empty()) { clearCrafted(); return; }
    craftedItem_ = item;
    const auto swing = craftedSwingProperties(item);
    baseCraftedSwingRate_ = swing.playbackRate;
    // For fixed work, momentum grows with the square root of the load.
    // Reversing a cut also costs angular effort about the saved grip.
    // Loaded effort saturates because heavy objects already have long cycles.
    const float translation = std::sqrt(swing.massKg);
    const float rotation = translation + 2 * std::sqrt(swing.inertiaKgM2);
    craftedSwingCost_ = .032f + .18f * rotation / (6 + rotation);
    craftedThrustCost_ = .024f + .11f * translation / (6 + translation);
    updateCraftedRates();
    swingMovementScales_[2] = viewer::swingMovementScale(swing.inertiaKgM2);
    auto& state = weapons_[craftedSlot];
    state.owned = true;
    state.itemId = item.id();
    state.config.name = item.inventory().name;
}
void Weapons::clearCrafted() {
    craftedItem_.reset();
    swingMovementScales_[2] = 1;
    weapons_[craftedSlot].owned = false;
    weapons_[craftedSlot].itemId = 0;
    crafted_.cancel();
    if (slot_ == craftedSlot) {
        slot_ = weapons_[handlingSlot].owned ? handlingSlot : punchSlot;
        cancelTrigger();
    }
}
void Weapons::trigger(bool held) {
    sword_.trigger(slot_ == swordSlot && held);
    axe_.trigger(slot_ == axeSlot && held);
    crafted_.trigger(slot_ == craftedSlot && held);
    if (held && !held_) {
        pressed_ = true;
        punchStyle_ = PunchStyle::straight;
        punchDrag_.consume();
    }
    if (!held) emptyClicked_ = false;
    held_ = held;
}
void Weapons::dragPunch(glm::vec2 pixels) {
    if (slot_ != punchSlot) return;
    if (const auto style = punchDrag_.move(pixels)) {
        punchStyle_ = *style;
        pressed_ = true;
    }
}
void Weapons::secondaryTrigger(bool held, double seconds) {
    if (held == secondaryHeld_) return;
    secondaryHeld_ = held;
    aiming_ = held && slot_ < 3 && !reloading_ && equipped().owned && !equipped().config.hasScope;
    if (!held) punchDrag_.release();
    else if (slot_ == punchSlot)
        punchDrag_.press(!held_ && !pressed_ && seconds >= equipped().readyAt);
    sword_.thrust(slot_ == swordSlot && held);
    axe_.thrust(slot_ == axeSlot && held);
    crafted_.thrust(slot_ == craftedSlot && held, isKnife(craftedItem()));
    if (!std::isfinite(seconds)) { grenadeChargeAt_.reset(); return; }
    if (held) {
        const auto& weapon = equipped();
        if (weapon.config.grenade && weapon.owned && !reloading_ &&
            weapon.loaded >= weapon.config.ammoPerShot && seconds >= weapon.readyAt)
            grenadeChargeAt_ = seconds;
    } else if (grenadeChargeAt_) {
        const double elapsed = std::max(0.0, seconds - *grenadeChargeAt_);
        pendingGrenadePower_ = throwChargePower(elapsed);
        grenadeChargeAt_.reset();
    }
}
float Weapons::updateCraftedAttack(SwordMelee& gesture, double seconds, float waterSpeed,
                                    const PlayerExertion& exertion, std::uint32_t seed) const {
    if (slot_ != craftedSlot || !craftedItem_) return 0;
    const MeleeStrain fatigue(exertion,seed);
    if (!gesture.update(seconds, waterSpeed * fatigue.speed, fatigue.yaw)) return 0;
    return gesture.attack() == MeleeAttack::Swing ? craftedSwingCost_ : craftedThrustCost_;
}
void Weapons::updateCraftedRates() {
    if (!craftedItem_) return;
    const float mass = craftedItem_->inventory().model.massKg;
    const float speed = muscleSpeedMultiplier(meleeStrength_);
    crafted_.setPlaybackRate(baseCraftedSwingRate_ * speed);
    crafted_.setThrustPlaybackRate(meleeThrustPlaybackRate(mass) * speed);
}
void Weapons::setMeleeStrength(float upperBodyMuscleMass) {
    if (!std::isfinite(upperBodyMuscleMass)) return;
    meleeStrength_ = std::clamp(upperBodyMuscleMass, PlayerAttributes::minimumMuscleMass, PlayerAttributes::maximumMuscleMass);
    // The Laser Sword and legacy Axe retain their original thrust work curve.
    sword_.setThrustPlaybackRate(meleeThrustPlaybackRate(meleeItems_[0]->inventory().model.massKg, meleeStrength_));
    axe_.setThrustPlaybackRate(meleeThrustPlaybackRate(meleeItems_[1]->inventory().model.massKg, meleeStrength_));
    updateCraftedRates();
}
void Weapons::cancelPrimaryTrigger() {
    held_ = pressed_ = emptyClicked_ = false;
    punchDrag_.release();
    sword_.cancel();
    axe_.cancel();
    crafted_.cancel();
}
void Weapons::cancelTrigger() {
    aiming_ = false;
    cancelPrimaryTrigger();
    grenadeChargeAt_.reset();
    pendingGrenadePower_.reset();
}
bool Weapons::fire(double seconds) {
    return fireAttempt(seconds) == WeaponFireResult::fired;
}
WeaponFireResult Weapons::fireAttempt(double seconds, const std::function<bool()>& accept) {
    if (equipped().config.grenade) {
        cancelTrigger();
        return WeaponFireResult::none;
    }
    return tryFire(seconds, [&](float) { return !accept || accept(); });
}
WeaponFireResult Weapons::fireAttempt(double seconds, PlayerInventory& inventory, WeaponReload& reload,
                                     const std::function<bool(float, float)>& accept) {
    auto& weapon = weapons_[slot_];
    const Item* throwable = nullptr;
    if (weapon.config.grenade) {
        throwable = inventory.find(weapon.itemId);
        if (!throwable || throwable->gameplay().id != weapon.config.id) {
            cancelTrigger();
            return WeaponFireResult::none;
        }
        if (isMolotov(weapon.config) && throwable->liquidFillLitres() <= 0) weapon.loaded = 0;
    }
    const auto result = tryFire(seconds, [&](float power) {
        return !accept || accept(power, throwable ? itemMassKg(*throwable, 0) : 0.f);
    });
    if (result == WeaponFireResult::fired && throwable) reload.replaceThrownGrenade(*this, inventory, seconds);
    return result;
}
WeaponFireResult Weapons::tryFire(double seconds, const std::function<bool(float)>& accept) {
    auto& weapon = weapons_[slot_];
    if (grenadeChargeAt_ && std::isfinite(seconds) && seconds - *grenadeChargeAt_ >= throwChargeSeconds) {
        pendingGrenadePower_ = 1;
        grenadeChargeAt_.reset();
    }
    const bool primary = pressed_ || (held_ && weapon.config.automatic);
    const bool requested = primary || pendingGrenadePower_.has_value();
    const float throwPower = primary ? 1.f : pendingGrenadePower_.value_or(1.f);
    pendingGrenadePower_.reset();
    if (primary) grenadeChargeAt_.reset();
    pressed_ = false;
    if (spraySlot(slot_) || slot_ == handlingSlot || weapon.config.melee || reloading_ || !weapon.owned || !requested || !std::isfinite(seconds) || seconds < weapon.readyAt) return WeaponFireResult::none;
    if (weapon.loaded < weapon.config.ammoPerShot) {
        if (emptyClicked_) return WeaponFireResult::none;
        emptyClicked_ = true;
        return WeaponFireResult::empty;
    }
    if (accept && !accept(throwPower)) return WeaponFireResult::none;
    if (!weapon.config.grenade) weapon.loaded -= weapon.config.ammoPerShot;
    weapon.readyAt = seconds + weapon.config.shotIntervalSeconds;
    grenadeThrowPower_ = throwPower;
    emptyClicked_ = false;
    return WeaponFireResult::fired;
}
void Weapons::synchronizeOwnership(const PlayerInventory& inventory, std::size_t equipped, int loaded,
    ItemId equippedItem, const std::map<ItemId, WeaponItem>& magazines) {
    spares_.clear();
    for (std::size_t i = 0; i < weaponIds.size(); ++i) {
        weapons_[i].owned = false;
        weapons_[i].itemId = 0;
    }
    for (const auto& [id, item] : inventory.items()) {
        const auto slot = nativeWeaponSlot(item);
        if (!slot) continue;
        const auto found = magazines.find(id);
        const auto magazine = found == magazines.end() ?
            WeaponItem{*slot, item.gameplay().grenade ? 1 : weapons_[*slot].loaded, 0} : found->second;
        if (!storeWeapon(item, magazine)) throw std::invalid_argument("Invalid inventory weapon " + std::to_string(id));
    }
    if (equipped == craftedSlot) {
        if (!equipCrafted(inventory, equippedItem)) throw std::invalid_argument("Invalid equipped crafted item");
    } else if (spraySlot(equipped)) {
        const auto* can=inventory.find(equippedItem);
        if (!can || firstSpraySlot+can->sprayColor()!=equipped || !equipSpray(*can))
            throw std::invalid_argument("Invalid equipped spray can");
    } else if (equipped < weapons_.size() && weapons_[equipped].owned) {
        if (!equip(equipped, equippedItem)) throw std::invalid_argument("Invalid equipped inventory instance");
        if (weapons_[equipped].config.isHEGrenade() && loaded != 1)
            throw std::invalid_argument("Invalid equipped HE grenade");
        if (equipped < weaponIds.size())
            weapons_[equipped].loaded = std::clamp(loaded, 0, weapons_[equipped].config.magazineCapacity);
    }
    syncAmmo(inventory);
}
void Weapons::syncAmmo(const PlayerInventory& inventory) {
    for (auto slot=firstSpraySlot; slot<equipmentSlotCount; ++slot) {
        auto& state=weapons_[slot];
        if (!state.owned || inventory.owns(state.itemId)) continue;
        state.owned=false;
        state.itemId = 0;
        if (slot_==slot) {
            slot_=weapons_[handlingSlot].owned ? handlingSlot : punchSlot;
            cancelTrigger();
        }
    }
    for (std::size_t i = 0; i < ids.size(); ++i) {
        auto& weapon = weapons_[i];
        weapon.reserve = weapon.config.grenade ? 0 : inventory.ammoCount(weapon.config.ammoType);
        if (isMolotov(weapon.config)) unloadDrainedBottle(inventory, weapon.itemId, weapon.loaded);
    }
    for (auto& [id, spare] : spares_) {
        auto& weapon = weapons_[spare.slot];
        if (isMolotov(weapon.config)) unloadDrainedBottle(inventory, id, spare.loaded);
        if (weapon.config.grenade) weapon.reserve += spare.loaded;
    }
    if (craftedItem_) {
        const auto* stored = inventory.find(craftedItem_->id());
        if (!stored || !stored->crafted()) { clearCrafted(); return; }
        bool changed=stored->tags()!=craftedItem_->tags();
        const auto& parts=stored->inventory().model.parts;
        const auto& previous=craftedItem_->inventory().model.parts;
        if (parts.size()==previous.size()) {
            for (std::size_t part=0;part<parts.size();++part)
                changed|=parts[part].tags!=previous[part].tags ||
                    parts[part].bladeEdges!=previous[part].bladeEdges || parts[part].thrustPoint!=previous[part].thrustPoint;
            if (changed) craftedItem_=*stored;
        }
    }
}
std::optional<WeaponItem> Weapons::discard() {
    return discard(slot_);
}
std::optional<WeaponItem> Weapons::discard(std::size_t slot) {
    if (slot >= weaponIds.size()) return {};
    auto& weapon = weapons_[slot];
    if (reloading_ || !weapon.owned) return {};
    const WeaponItem item{slot,weapon.loaded,weapon.readyAt};
    const auto spare = std::find_if(spares_.begin(), spares_.end(),
        [slot](const auto& entry) { return entry.second.slot == slot; });
    if (spare != spares_.end()) {
        weapon.itemId = spare->first;
        weapon.loaded = spare->second.loaded;
        weapon.readyAt = spare->second.readyAt;
        spares_.erase(spare);
        if (slot_ == slot) cancelTrigger();
        return item;
    }
    weapon.owned = false;
    weapon.itemId = 0;
    weapon.loaded = 0;
    cancelTrigger();
    for (std::size_t offset=1; slot_ == slot && offset<weapons_.size(); ++offset) {
        const auto next = (item.slot+offset)%weapons_.size();
        if (weapons_[next].owned) { slot_ = next; break; }
    }
    return item;
}
std::optional<WeaponItem> Weapons::carriedWeapon(ItemId id) const {
    for (std::size_t slot = 0; slot < weaponIds.size(); ++slot) {
        const auto& weapon = weapons_[slot];
        if (weapon.owned && weapon.itemId == id) return WeaponItem{slot, weapon.loaded, weapon.readyAt};
    }
    const auto spare = spares_.find(id);
    if (spare == spares_.end()) return {};
    return spare->second;
}
std::optional<WeaponItem> Weapons::discardItem(ItemId id) {
    if (reloading_) return {};
    const auto item = carriedWeapon(id);
    if (!item) return {};
    if (spares_.erase(id)) return item;
    return discard(item->slot);
}
bool Weapons::storeWeapon(const Item& item, WeaponItem magazine) {
    const auto slot = nativeWeaponSlot(item);
    if (reloading_ || !item.id() || !slot || *slot != magazine.slot || carriedWeapon(item.id()) ||
        !weapons_[*slot].config.validLoad(magazine.loaded) ||
        !std::isfinite(magazine.readyAt) || magazine.readyAt < 0) return false;
    auto& weapon = weapons_[*slot];
    if (isMolotov(weapon.config) && item.liquidFillLitres() <= 0) magazine.loaded = 0;
    if (weapon.owned) return spares_.emplace(item.id(), magazine).second;
    weapon.owned = true;
    weapon.itemId = item.id();
    weapon.loaded = magazine.loaded;
    weapon.readyAt = magazine.readyAt;
    return true;
}
std::string Weapons::status() const {
    if (spraySlot(slot_)) return equipped().config.name + " | Hold left click to spray";
    if (slot_ == stakeSlot) return "Stake | F to throw";
    if (slot_ == swordSlot) return equipped().config.name + " | left click + drag to cut";
    if (slot_ == axeSlot) return weapons_[axeSlot].config.name + " | left click + drag to chop";
    if (slot_ == craftedSlot) return weapons_[craftedSlot].config.name + " | left click + drag to swing";
    if (slot_ == handlingSlot) return "Object handling";
    if (slot_ == punchSlot) return "Fists";
    if (slot_ == kickSlot) return "Kick";
    const auto& weapon = equipped();
    if (!weapon.owned) return "Unarmed";
    return weapon.config.name + " " + std::to_string(weapon.loaded) + "/" +
        std::to_string(weapon.config.magazineCapacity) + " | reserve " + std::to_string(weapon.reserve);
}

bool weaponViewVisible(const WeaponConfig& config, std::uint32_t loaded, bool coolingDown) {
    return !config.grenade || (!coolingDown && loaded >= static_cast<std::uint32_t>(config.ammoPerShot));
}

std::vector<glm::vec3> weaponShotDirections(const WeaponConfig& config, glm::vec3 forward) {
    if (sprayColorIndex(config.id)!=noSprayColor || config.grenade || config.melee || config.id == "punch" || config.id == "kick" || config.id == "object_handling") return {};
    forward = glm::normalize(forward);
    std::vector<glm::vec3> result{forward};
    const auto reference = std::abs(forward.y) > .99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    const auto right = glm::normalize(glm::cross(forward, reference));
    const auto up = glm::cross(right, forward);
    const float radius = std::tan(glm::radians(config.spreadDegrees));
    for (int i = 1; i < config.pellets; ++i) {
        const float angle = 2 * glm::pi<float>() * (i - 1) / (config.pellets - 1);
        result.push_back(glm::normalize(forward + radius * (std::cos(angle) * right + std::sin(angle) * up)));
    }
    return result;
}
} // namespace viewer
