#include "weapons.hpp"
#include "weapon_reload.hpp"
#include "inventory/inventory_config.hpp"
#include "crafted_swing.hpp"
#include "melee_grip.hpp"
#include "swing_movement.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void click(viewer::Weapons& weapons) { weapons.trigger(false); weapons.trigger(true); }
void swingMovementLoad() {
    viewer::Weapons weapons(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY, true);
    require(weapons.swingMovementScale(1.) == 1, "Idle equipment must allow ordinary movement");
    for (const auto slot : {viewer::swordSlot, viewer::axeSlot}) {
        require(weapons.equip(slot), "The movement fixture must equip each native directional weapon");
        const auto inertia = viewer::craftedSwingProperties(weapons.meleeItem()->inventory().model, viewer::modelYMeleeGrip()).inertiaKgM2;
        const float expected = viewer::swingMovementScale(inertia);
        weapons.trigger(false); weapons.trigger(true); weapons.directionalMelee().drag({40, 0});
        require(weapons.directionalMelee().update(1), "The movement fixture must start a native swing");
        for (const double seconds : {1., 1.2, 1.4})
            require(std::abs(weapons.swingMovementScale(seconds) - expected) < 1e-6f,
                    "Native physical inertia must limit movement throughout windup, cut and recovery");
        require(weapons.swingMovementScale(2.) == 1, "Completed native swings must restore ordinary movement");
    }
    viewer::ItemInventoryConfig definition;
    definition.name = "Movement fixture"; definition.type = "equipment"; definition.width = definition.height = 1;
    const viewer::Item prototype("movement_fixture", definition, {}, {});
    viewer::ItemModelConfig model;
    model.massKg = 3 * viewer::swingStopInertiaKgM2;
    viewer::ItemModelPart cube;
    cube.name = "load"; cube.material = "steel"; cube.size = {1, 1, 1};
    model.parts.push_back(cube); // A unit cube has I = mass / 6 around its centre.
    viewer::PlayerInventory inventory(viewer::loadStorageLoadout(std::filesystem::path(VIEWER_INVENTORY).parent_path()/"storage"),{});
    require(!weapons.equipCrafted(inventory,0), "An unissued definition was equippable");
    const auto partial = prototype.withCrafting(model, {{}}).withId(101);
    require(inventory.insert(partial,0,{viewer::backpackStorageReference(inventory.storage().backpack->id),0,0}) &&
            weapons.equipCrafted(inventory,partial.id()) && weapons.swingMovementScale(1.) == 1,
            "Carrying a crafted object without swinging must not limit movement");
    weapons.trigger(false); weapons.trigger(true); weapons.craftedMelee().drag({40, 0});
    require(weapons.craftedMelee().update(3), "The movement fixture must start a crafted swing");
    const float rate = weapons.craftedMelee().playbackRate();
    for (const float elapsed : {0.f, .2f, .4f})
        require(std::abs(weapons.swingMovementScale(3. + elapsed / rate) - .5f) < 1e-6f,
                "Half the stopping inertia must halve normal movement through scaled animation phases");
    require(weapons.swingMovementScale(3. + (viewer::swordDurationSeconds + .01) / rate) == 1,
            "Crafted movement load must finish at the scaled recovery endpoint");
    model.massKg *= 4;
    weapons.synchronizeCrafted(partial.withCrafting(model, {{}}));
    require(weapons.swingMovementScale(viewer::SwordPose{{1, 0}, .2f}) == 0,
            "Changing the equipped geometry must refresh the movement load for predicted poses");
    weapons.cancelTrigger();
    require(weapons.swingMovementScale(3.) == 1, "Cancelling a swing must remove its movement limit");
    require(weapons.equip(0) && weapons.swingMovementScale(viewer::SwordPose{{1, 0}, .2f}) == 1,
            "A different equipment slot must not inherit a stale directional movement limit");
}
struct GrenadeHand {
    viewer::Weapons& weapons;
    viewer::PlayerInventory inventory = viewer::loadPlayerInventory(std::filesystem::path(VIEWER_INVENTORY).parent_path());
    viewer::WeaponReload reload{};
    bool fire(double seconds) {
        reload.update(weapons, inventory, seconds);
        return weapons.fireAttempt(seconds, inventory, reload) == viewer::WeaponFireResult::fired;
    }
};
void chargedGrenades() {
    for (const auto duration : {0.0, .1, .2, .5, 1.0, 2.0, 3.0}) {
        viewer::Weapons weapons(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY);
        GrenadeHand weaponsHand{weapons};
        weapons.equip(4);
        const auto initial = weapons.equipped().itemId;
        weapons.secondaryTrigger(true, 0);
        require(!weaponsHand.fire(0), "Right press must charge without consuming a grenade");
        require(weaponsHand.inventory.owns(initial), "Charging must preserve ammo");
        weapons.secondaryTrigger(false, duration);
        require(weaponsHand.fire(duration), "Right release must drop or throw one grenade");
        const float expected = duration <= .2 ? 0.f : float(std::min(duration / 2, 1.0));
        require(std::abs(weapons.grenadeThrowPower() - expected) < .0001f, "Charge must scale linearly and cap at full power");
        require(!weaponsHand.inventory.owns(initial) && weapons.equipped().reserve == 4 && !weaponsHand.fire(10), "Release must consume exactly one grenade");
    }
    viewer::Weapons weapons(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY);
    GrenadeHand weaponsHand{weapons};
    weapons.equip(4);
    weapons.secondaryTrigger(true, 0);
    require(!weaponsHand.fire(1.999) && weaponsHand.fire(2), "Holding must throw automatically at two seconds");
    require(weapons.grenadeThrowPower() == 1 && !weaponsHand.fire(10), "Maximum charge must match primary power and never repeat");
    weapons.secondaryTrigger(false, 10);
    require(!weaponsHand.fire(10), "Release after automatic throw must not throw again");

    for (const bool switchWeapon : {false, true}) {
        viewer::Weapons cancelled(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY);
        GrenadeHand cancelledHand{cancelled};
        cancelled.equip(4);
        cancelled.secondaryTrigger(true, 0);
        if (switchWeapon) { cancelled.equip(0); cancelled.equip(4); }
        else cancelled.cancelTrigger();
        cancelled.secondaryTrigger(true, 3);
        require(!cancelledHand.fire(3), "Cancellation must not restart an already held charge");
        cancelled.secondaryTrigger(false, 3);
        require(!cancelledHand.fire(3), "Cancellation must discard the charge without throwing");
        cancelled.secondaryTrigger(true, 4);
        cancelled.secondaryTrigger(false, 5);
        require(cancelledHand.fire(5) && cancelled.grenadeThrowPower() == .5f, "A fresh click must rearm after cancellation");
    }
    viewer::Weapons primary(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY);
    GrenadeHand primaryHand{primary};
    primary.equip(4); primary.secondaryTrigger(true, 0); click(primary);
    require(primaryHand.fire(.5) && primary.grenadeThrowPower() == 1, "Primary click must keep full power while charging");
    primary.secondaryTrigger(false, 1);
    require(!primaryHand.fire(10), "Primary throw must consume the pending secondary charge");
    primary.equip(0); primary.secondaryTrigger(true, 20); primary.secondaryTrigger(false, 21);
    require(!primaryHand.fire(21), "Unscoped firearms must ignore secondary trigger");

    viewer::Weapons selecting(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY);
    GrenadeHand selectingHand{selecting};
    selecting.equip(4);
    selecting.secondaryTrigger(true, 0);
    selecting.trigger(true);
    selecting.cancelPrimaryTrigger();
    require(!selectingHand.fire(1), "Opening selection must discard a queued primary throw without interrupting the charge");
    selecting.secondaryTrigger(false, 1);
    selecting.cancelPrimaryTrigger();
    require(selectingHand.fire(1) && selecting.grenadeThrowPower() == .5f,
            "Opening or browsing selection must preserve a charged secondary release");
}
void firing() {
    viewer::Weapons weapons(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY);
    require(weapons.equipped().config.id == "pistol", "Inventory must select starting weapon");
    weapons.secondaryTrigger(true,0);
    require(weapons.aiming(),"A held secondary trigger should aim the pistol");
    weapons.cancelTrigger();
    weapons.secondaryTrigger(true,0);
    require(!weapons.aiming(),"Interrupted aim must wait for a fresh press");
    weapons.secondaryTrigger(false,0);
    weapons.secondaryTrigger(true,0);
    require(weapons.aiming(),"A physical release must rearm aiming");
    weapons.secondaryTrigger(false,0);
    require(!weapons.aiming(),"Release should return to hip fire");
    const int loaded = weapons.equipped().loaded, reserve = weapons.equipped().reserve;
    click(weapons);
    require(weapons.fire(0), "First press must fire immediately");
    require(!weapons.fire(10), "Holding semi-auto must not fire again");
    click(weapons);
    require(!weapons.fire(.1), "Cooldown must reject fast click");
    require(!weapons.fire(.4), "Rejected semi-auto click must not be queued");
    click(weapons);
    require(weapons.fire(.4), "New press after cooldown must fire");
    require(weapons.equipped().loaded == loaded - 2, "Shots must consume magazine rounds");
    require(weapons.equipped().reserve == reserve, "Shots must not consume reserve directly");
    require(!weapons.equip(viewer::weaponIds.size()), "Invalid slot must not equip");

    weapons.equip(1); click(weapons);
    require(weapons.fire(1), "SMG must fire on press");
    require(!weapons.fire(1.01) && weapons.fire(1.09), "Held SMG must respect cooldown and repeat");
    weapons.trigger(false);
    require(!weapons.fire(2), "Released SMG must stop");
    click(weapons); weapons.cancelTrigger();
    require(!weapons.fire(2), "Cancelled input must stop automatic fire");
    click(weapons); weapons.equip(0); weapons.equip(1);
    require(!weapons.fire(2), "Switching weapons must clear held trigger");
    click(weapons);
    require(!weapons.fire(1.1), "Switching must preserve each weapon's cooldown");
    require(weapons.fire(10), "Held automatic must resume after cooldown");
    int shots = 1;
    for (int i = 0; i < 40; ++i) if (weapons.fire(11 + i)) ++shots;
    require(shots == 28 && weapons.equipped().loaded == 0, "Automatic fire must stop at empty magazine");
    require(!weapons.fire(100), "Empty gun must not fire");
    weapons.equip(0);
    require(weapons.equipped().reserve == reserve, "SMG firing must not touch pistol reserve ammo");
}

void pelletPattern() {
    viewer::Weapons weapons(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY);
    weapons.equip(2); click(weapons);
    const int shells = weapons.equipped().loaded;
    require(weapons.fire(0) && weapons.equipped().loaded == shells - 1, "Shotgun must consume one shell, not eight rounds");
    for (const auto forward : {glm::vec3(0,0,-1), glm::vec3(0,1,0), glm::vec3(1,0,0)}) {
        const auto rays = viewer::weaponShotDirections(weapons.equipped().config, forward);
        require(rays.size() == 8 && glm::length(rays[0] - forward) < .0001f, "Shotgun must cast eight rays with centered pellet");
        for (std::size_t i = 1; i < rays.size(); ++i) {
            require(std::abs(glm::length(rays[i]) - 1) < .0001f, "Pellet directions must be normalized");
            const float angle = glm::degrees(std::acos(glm::clamp(glm::dot(rays[i], forward), -1.0f, 1.0f)));
            require(angle > 3.9f && angle < 4.1f, "Peripheral pellets must spread four degrees from aim");
            require(glm::length(rays[i] - rays[(i == 1) ? rays.size() - 1 : i - 1]) > .01f,
                    "Pellets must use distinct directions");
        }
    }
    weapons.equip(3);
    require(weapons.equipped().config.hasScope &&
            viewer::weaponShotDirections(weapons.equipped().config, {0,0,-1}).size() == 1,
            "Sniper must have scope and single ray");
}

void dryFire() {
    using Result = viewer::WeaponFireResult;
    viewer::Weapons weapons(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY);
    weapons.equip(1);
    click(weapons);
    const auto rounds = weapons.equipped().loaded;
    for (int i = 0; i < rounds; ++i)
        require(weapons.fireAttempt(i) == Result::fired, "Held SMG consumes its magazine normally");
    require(weapons.fireAttempt(rounds - 1 + .01) == Result::none, "Shot cooldown cannot produce an empty click");
    int callbacks = 0;
    require(weapons.fireAttempt(rounds, [&] { ++callbacks; return true; }) == Result::empty && callbacks == 0,
            "An empty trigger must report empty without starting the physical action");
    require(weapons.fireAttempt(rounds + 1) == Result::none && weapons.fireAttempt(rounds + 2) == Result::none,
            "Holding an empty gun cannot spam clicks every frame");
    click(weapons);
    require(weapons.fireAttempt(rounds + 3) == Result::empty, "A new trigger press allows one more empty click");
    require(weapons.equipped().loaded == 0, "Dry fire cannot consume ammunition");
}

void punchesNeedNoAmmo() {
    viewer::Weapons weapons(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY, true);
    viewer::Weapons networkInventory(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY);
    require(!networkInventory.equip(viewer::punchSlot), "Multiplayer inventory must not expose unreplicated melee");
    const auto rounds = weapons.equipped().loaded;
    require(weapons.equip(viewer::punchSlot), "Fists must always be owned");
    click(weapons);
    require(weapons.fire(0), "A click must punch without ammunition");
    require(!weapons.fire(1), "Holding must not repeat punches");
    click(weapons);
    require(!weapons.fire(.1) && !weapons.fire(1), "Cooldown clicks must not queue a punch");
    click(weapons);
    require(weapons.fire(1), "A fresh click must punch after cooldown");
    require(weapons.equipped().loaded == 0, "Fists must not consume ammo");
    require(!weapons.discard() && weapons.equipped().owned, "Fists must not become a dropped equippable weapon");
    require(viewer::weaponShotDirections(weapons.equipped().config, {0,0,-1}).empty(), "Fists must never emit hitscan bullets");
    require(weapons.equip(viewer::kickSlot) && !weapons.discard() &&
            viewer::weaponShotDirections(weapons.equipped().config, {0,0,-1}).empty(),
            "Kick must be an unarmed skill without firearm effects");
    click(weapons);
    require(weapons.fire(2) && !weapons.fire(3), "Holding a kick must not repeat");
    click(weapons);
    require(!weapons.fire(2.9) && !weapons.fire(3), "Early kicks must not queue");
    click(weapons);
    require(weapons.fire(3) && weapons.equipped().loaded == 0, "A fresh kick must need no ammo");
    weapons.equip(0);
    require(weapons.equipped().loaded == rounds, "Unarmed attacks must preserve firearm ammunition");
}

void physicalActionAcceptance() {
    using Result = viewer::WeaponFireResult;
    viewer::Weapons weapons(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY, true);
    require(weapons.equip(viewer::punchSlot), "Acceptance fixture must equip fists");
    bool available = false;
    int attempts = 0;
    const auto accept = [&] { ++attempts; return available; };
    require(weapons.fireAttempt(1, accept) == Result::none && attempts == 0,
            "No trigger must not attempt a physical action");
    const auto readyAt = weapons.equipped().readyAt;
    click(weapons);
    require(weapons.fireAttempt(1, accept) == Result::none && attempts == 1 &&
            weapons.equipped().readyAt == readyAt,
            "A rejected physical punch must not spend its cooldown");
    available = true;
    require(weapons.fireAttempt(1, accept) == Result::none && attempts == 1,
            "Holding a rejected punch must not retry when the arm becomes available");
    click(weapons);
    require(weapons.fireAttempt(1, accept) == Result::fired && attempts == 2 &&
            weapons.equipped().readyAt == 1.5,
            "A fresh press after rejection must start immediately and commit one cooldown");
    click(weapons);
    require(weapons.fireAttempt(1.1, accept) == Result::none && attempts == 2 &&
            weapons.fireAttempt(1.5, accept) == Result::none && attempts == 2,
            "Cooldown clicks must neither start nor queue a physical action");

    weapons.equip(0);
    const auto loaded = weapons.equipped().loaded;
    const auto firearmReadyAt = weapons.equipped().readyAt;
    available = false;
    click(weapons);
    require(weapons.fireAttempt(2, accept) == Result::none && attempts == 3 &&
            weapons.equipped().loaded == loaded && weapons.equipped().readyAt == firearmReadyAt,
            "Rejected actions must not consume ammunition or cooldown");
    available = true;
    click(weapons);
    require(weapons.fireAttempt(2, accept) == Result::fired && attempts == 4 &&
            weapons.equipped().loaded == loaded - 1,
            "Accepted actions must still consume ammunition exactly once");
}

void fixtures(const std::filesystem::path& scratch) {
    std::filesystem::create_directories(scratch / "weapons");
    for (const auto* id : viewer::weaponIds) {
        const auto filename = std::string(id) + ".gameplay.toml";
        std::filesystem::copy_file(std::filesystem::path(VIEWER_WEAPON_CONFIGS) / filename, scratch / "weapons" / filename,
                                  std::filesystem::copy_options::overwrite_existing);
    }
    for (const auto* id : {"sword", "axe"}) for (const auto* suffix : {"inventory.toml", "gameplay.toml"}) {
        const auto filename = std::string(id) + "." + suffix;
        std::filesystem::copy_file(std::filesystem::path(VIEWER_WEAPON_CONFIGS) / filename, scratch / "weapons" / filename,
                                  std::filesystem::copy_options::overwrite_existing);
    }
    std::filesystem::copy(std::filesystem::path(VIEWER_WEAPON_CONFIGS).parent_path() / "ammo", scratch / "ammo",
        std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
    const auto inventory = scratch / "inventory.toml";
    const auto write = [&](const std::string& text) { std::ofstream(inventory) << text; };
    const std::string base = "equipped = 'pistol'\n[weapons]\npistol = 3\n[ammo.reserve]\n"
                             "item = 'pistol_rounds'\nquantity = 1\n";
    write(base);
    viewer::Weapons partial(scratch / "weapons", inventory);
    require(!partial.equip(1), "Inventory omission must remove ownership");
    require(partial.equipped().loaded == 3 && partial.equipped().reserve == 1,
            "Initial reserves must be read from ammo item stacks");
    {
        std::ifstream input(scratch / "ammo/pistol_rounds.inventory.toml");
        std::string descriptor{std::istreambuf_iterator<char>(input), {}};
        const std::string originalId = "id = \"pistol_rounds\"";
        descriptor.replace(descriptor.find(originalId), originalId.size(), "id = \"alternate\"");
        std::ofstream(scratch / "ammo/alternate.inventory.toml") << descriptor;
        auto aliased = base;
        const std::string originalItem = "item = 'pistol_rounds'";
        aliased.replace(aliased.find(originalItem), originalItem.size(), "item = 'alternate'");
        write(aliased);
        viewer::Weapons alternative(scratch / "weapons", inventory);
        require(alternative.equipped().reserve == 1,
            "A descriptor ID different from ammo_type must still initialize the correct reserve cache");
        write(base);
    }
    // Configure a two-round shot; parsing must affect real firing.
    const std::string customConfig =
        "name = 'Test pistol'\nammo_type = 'pistol_rounds'\ncaliber = 'high'\nshot_interval_seconds = 2\ndraw_time_seconds = 0.45\nreload_time_seconds = 1.25\n"
        "automatic = false\nhas_scope = false\npellets = 1\nspread_degrees = 0\n"
        "magazine_capacity = 7\nammo_per_shot = 2\nmuzzle_position = [0.01, 0.02, -0.3]\n"
        "hip_fire_inaccuracy_degrees = [0.25, 0.5, 1]\n";
    std::ofstream(scratch / "weapons/pistol.gameplay.toml") << customConfig;
    viewer::Weapons doubleShot(scratch / "weapons", inventory);
    require(doubleShot.equipped().config.caliber == viewer::ShotCaliber::high,
            "TOML caliber must configure the shot damage category");
    require(doubleShot.equipped().config.drawTimeSeconds == .45, "Draw time must come from gameplay TOML");
    require(doubleShot.equipped().config.reloadTimeSeconds == 1.25, "Reload time must come from gameplay TOML");
    require(doubleShot.equipped().config.hipFireInaccuracyDegrees == glm::vec3(.25f, .5f, 1),
            "Hip-fire standard deviations must come from gameplay TOML");
    require(glm::distance(doubleShot.equipped().config.muzzlePosition, glm::vec3(.01f, .02f, -.3f)) < 1e-6f,
            "TOML muzzle coordinates must preserve all three model-local axes");
    click(doubleShot);
    require(doubleShot.fire(0) && doubleShot.equipped().loaded == 1, "TOML ammo_per_shot must control consumption");
    click(doubleShot);
    require(!doubleShot.fire(1), "TOML cooldown must control repeat timing");
    click(doubleShot);
    require(!doubleShot.fire(2), "Insufficient magazine ammo must not fire a partial shot");
    const auto invalid = [&] {
        try { viewer::Weapons bad(scratch / "weapons", inventory); }
        catch (const std::exception&) { return; }
        throw std::runtime_error("Invalid inventory was accepted");
    };
    write("equipped = 'missing'\n[weapons]\n[ammo]\n"); invalid();
    write("equipped = 'pistol'\n[weapons]\npistol = 99\n[ammo.reserve]\nitem = 'pistol_rounds'\nquantity = 1\n"); invalid();
    auto negative = base; negative.replace(negative.find("quantity = 1"), 12, "quantity = -1");
    write(negative); invalid();
    auto excessive = base; excessive.replace(excessive.find("quantity = 1"), 12, "quantity = 61");
    write(excessive); invalid();
    write("this is not valid TOML"); invalid();
    write(base);
    for (const auto& change : std::vector<std::pair<std::string, std::string>>{
             {"shot_interval_seconds = 2", "shot_interval_seconds = nan"},
             {"shot_interval_seconds = 2", "shot_interval_seconds = 0"},
             {"reload_time_seconds = 1.25\n", ""},
             {"reload_time_seconds = 1.25", "reload_time_seconds = -1"},
             {"reload_time_seconds = 1.25", "reload_time_seconds = nan"},
             {"reload_time_seconds = 1.25", "reload_time_seconds = 'fast'"},
             {"draw_time_seconds = 0.45\n", ""},
             {"draw_time_seconds = 0.45", "draw_time_seconds = -1"},
             {"draw_time_seconds = 0.45", "draw_time_seconds = nan"},
             {"draw_time_seconds = 0.45", "draw_time_seconds = 'fast'"},
             {"pellets = 1", "pellets = 65"},
             {"spread_degrees = 0", "spread_degrees = 90"},
             {"hip_fire_inaccuracy_degrees = [0.25, 0.5, 1]", "aimed_inaccuracy_degrees = nan"},
             {"hip_fire_inaccuracy_degrees = [0.25, 0.5, 1]", "aimed_inaccuracy_degrees = -1"},
             {"hip_fire_inaccuracy_degrees = [0.25, 0.5, 1]", "hip_fire_inaccuracy_degrees = [0, 1]"},
             {"hip_fire_inaccuracy_degrees = [0.25, 0.5, 1]", "hip_fire_inaccuracy_degrees = [-1, 0, 1]"},
             {"hip_fire_inaccuracy_degrees = [0.25, 0.5, 1]", "hip_fire_inaccuracy_degrees = [0, nan, 1]"},
             {"hip_fire_inaccuracy_degrees = [0.25, 0.5, 1]", "hip_fire_inaccuracy_degrees = [1, 0.5, 2]"},
             {"hip_fire_inaccuracy_degrees = [0.25, 0.5, 1]", "hip_fire_inaccuracy_degrees = [0, 1, 30]"},
             {"magazine_capacity = 7", "magazine_capacity = 1"},
             {"ammo_per_shot = 2", "ammo_per_shot = 0"},
             {"automatic = false", "automatic = 'false'"},
             {"caliber = 'high'\n", ""},
             {"caliber = 'high'", "caliber = 'medium'"},
             {"caliber = 'high'", "caliber = 2"},
             {"muzzle_position = [0.01, 0.02, -0.3]\n", ""},
             {"muzzle_position = [0.01, 0.02, -0.3]", "muzzle_position = [0, 0]"},
             {"muzzle_position = [0.01, 0.02, -0.3]", "muzzle_position = [0, 0, 0, 0]"},
             {"muzzle_position = [0.01, 0.02, -0.3]", "muzzle_position = [0, nan, 0]"},
             {"muzzle_position = [0.01, 0.02, -0.3]", "muzzle_position = [0, 1e99, 0]"},
             {"muzzle_position = [0.01, 0.02, -0.3]", "muzzle_position = [0, 'zero', 0]"},
             {"has_scope = false\n", ""}}) {
        auto badConfig = customConfig;
        badConfig.replace(badConfig.find(change.first), change.first.size(), change.second);
        std::ofstream(scratch / "weapons/pistol.gameplay.toml") << badConfig;
        invalid();
    }
    std::ofstream(scratch / "weapons/pistol.gameplay.toml") << customConfig;
    for (const auto* id : {"sword", "axe"}) {
        const auto path = scratch / "weapons" / (std::string(id) + ".inventory.toml");
        std::ifstream input(path);
        std::string descriptor{std::istreambuf_iterator<char>(input), {}};
        const auto model = descriptor.find("\n[model]");
        require(model != std::string::npos, "The native fixture must start with physical geometry");
        descriptor.erase(model);
        std::ofstream(path) << descriptor;
    }
    viewer::Weapons legacy(scratch / "weapons", inventory, true);
    for (const auto slot : {viewer::swordSlot, viewer::axeSlot})
        require(legacy.equip(slot) && legacy.meleeItem()->inventory().model.parts.empty() &&
                legacy.meleeItem()->inventory().meleeDamage.has_value() &&
                legacy.swingMovementScale(viewer::SwordPose{{1, 0}, .2f}) == 1,
                "Configured native weapons without optional physical parts must still load and swing normally");
}
} // namespace
int main() {
    try {
        firing(); pelletPattern(); dryFire(); punchesNeedNoAmmo(); physicalActionAcceptance(); chargedGrenades(); swingMovementLoad();
        viewer::Weapons grenades(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY);
        require(grenades.equip(4) && grenades.equipped().config.isHEGrenade(), "HE grenade slot must be available");
        const auto visibleAt = [&](double seconds) {
            const auto& held = grenades.equipped();
            return viewer::weaponViewVisible(held.config, held.loaded, seconds < held.readyAt);
        };
        require(visibleAt(0), "A loaded, ready grenade must appear in the hand");
        GrenadeHand hand{grenades};
        const auto rounds = grenades.equipped().reserve + 1;
        click(grenades);
        require(hand.fire(0) && grenades.equipped().reserve == rounds - 2, "Throw consumes exactly one grenade");
        const auto readyAt = grenades.equipped().readyAt;
        require(!visibleAt(0) && !visibleAt(readyAt - .001), "The held grenade must remain hidden throughout retrieval");
        require(!hand.fire(10) && visibleAt(10) && viewer::weaponShotDirections(grenades.equipped().config, {0, 0, -1}).empty(),
                "Holding throw cannot repeat or create hitscan bullets");
        require(grenades.equip(0) && viewer::weaponViewVisible(grenades.equipped().config, 0, true),
                "Firearm models remain visible while cooling down or empty");
        require(grenades.equip(4), "Could not return to the spare grenade");
        for (int i = 1; i < rounds; ++i) {
            click(grenades);
            require(hand.fire(10 + i), "A new click after cooldown throws another grenade");
            hand.reload.update(grenades, hand.inventory, 10 + i + 1);
        }
        require(grenades.slot() == viewer::handlingSlot && !grenades.state(4).owned && !grenades.equip(4) &&
                !hand.reload.pending() && hand.inventory.hotbar()[6].empty(),
                "After the last grenade the hand and grenade shortcut must clear");
        fixtures(std::filesystem::current_path() / "weapon-test-fixtures");
        std::cout << "Weapon configuration, inventory, firing, and pellet tests passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
