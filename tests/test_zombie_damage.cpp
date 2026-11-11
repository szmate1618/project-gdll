#include "zombie_layer.hpp"
#include "weapons.hpp"
#include "simulation_clock.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

viewer::ZombieLayer target(float distance = 3) {
    viewer::ZombieLayer layer;
    layer.assets.emplace_back();
    layer.instances.emplace_back();
    auto& zombie = layer.instances[0];
    zombie.transform = zombie.restTransform = zombie.restRoot =
        glm::translate(glm::mat4(1), glm::vec3(0, 0, -distance));
    return layer;
}

viewer::ZombieLayer anatomicalTarget() {
    auto layer = target();
    auto& asset = layer.assets[0];
    struct Bone { const char* name; int parent; glm::vec3 origin; };
    const std::array<Bone, 21> bones{{
        {"pelvis", -1, {0, .85f, 0}}, {"torso", 0, {0, 1.15f, 0}},
        {"head", 1, {0, 1.65f, 0}}, {"hair", 2, {0, 1.75f, 0}},
        {"upper_arm_left", 1, {-.4f, 1.25f, 0}}, {"lower_arm_left", 4, {-.7f, 1.2f, 0}},
        {"hand_left", 5, {-1, 1.2f, 0}}, {"finger_left", 6, {-1.15f, 1.2f, 0}},
        {"upper_arm_right", 1, {.4f, 1.25f, 0}}, {"lower_arm_right", 8, {.7f, 1.2f, 0}},
        {"hand_right", 9, {1, 1.2f, 0}}, {"finger_right", 10, {1.15f, 1.2f, 0}},
        {"upper_leg_left", 0, {-.15f, .7f, 0}}, {"lower_leg_left", 12, {-.15f, .35f, 0}},
        {"foot_left", 13, {-.15f, .08f, .1f}}, {"toe_left", 14, {-.15f, .05f, .2f}},
        {"upper_leg_right", 0, {.15f, .7f, 0}}, {"lower_leg_right", 16, {.15f, .35f, 0}},
        {"foot_right", 17, {.15f, .08f, .1f}}, {"toe_right", 18, {.15f, .05f, .2f}},
        {"unmapped_hand", -1, {0, 2, 0}}
    }};
    for (const auto& bone : bones) {
        viewer::SkeletonBone node; node.name = bone.name; node.parent = bone.parent;
        node.referenceWorld = glm::translate(glm::mat4(1), bone.origin);
        node.inverseBind = glm::inverse(node.referenceWorld);
        asset.skeleton.push_back(node);
    }
    asset.ragdollBones = {0, 1, 2, 4, 5, 8, 9, 12, 13, 16, 17};
    asset.frameCount = 2; asset.duration = 1;
    for (int frame = 0; frame < 2; ++frame)
        for (const auto& bone : asset.skeleton) asset.boneFrames.push_back(bone.referenceWorld);
    asset.model.boundsMin = {-1.3f, 0, -.2f}; asset.model.boundsMax = {1.3f, 2.1f, .3f};
    layer.capsuleAssets.resize(1);
    for (const int bone : {1, 2, 6, 14}) {
        viewer::ZombieBoneCapsule capsule;
        capsule.bone = bone; capsule.a = {0, -.04f, 0}; capsule.b = {0, .04f, 0}; capsule.radius = .06f;
        capsule.headshot = bone == 2;
        layer.capsuleAssets[0].capsules.push_back(capsule);
    }
    layer.rebuildSpatialIndex();
    return layer;
}

void damageRegions() {
    using viewer::ShotCaliber;
    using Region = viewer::ZombieDamageRegion;
    viewer::ZombieDamage damage;
    require(damage.hit(0, ShotCaliber::low, Region::limb) == .95f &&
            damage.hit(0, ShotCaliber::low, Region::limb) == .90f,
            "Successive low-caliber limb hits must each remove exactly five percent health");
    require(damage.hit(1, ShotCaliber::high, Region::limb) == .9f,
            "High-caliber limb hits must remove ten percent health");
    require(damage.hit(2, ShotCaliber::low, Region::torso) == .9f &&
            damage.hit(3, ShotCaliber::low, Region::head) == .8f,
            "Torso and head regions must retain their ordinary and doubled firearm damage");
    require(std::abs(damage.hit(4, .037f, Region::limb) - .9815f) < 1e-6f &&
            std::abs(damage.hit(4, ShotCaliber::low, Region::limb) - .9315f) < 1e-6f,
            "A limb bullet must preserve fractional health left by an earlier continuous limb impact");
    require(std::abs(damage.hit(5, .037f, Region::torso) - .963f) < 1e-6f &&
            std::abs(damage.hit(6, .037f, Region::head) - .926f) < 1e-6f,
            "Continuous torso and head damage must use the same regional multipliers");

    auto layer = anatomicalTarget();
    auto asset = layer.assets[0];
    require(viewer::zombieDamageRegion(asset, 0) == Region::torso &&
            viewer::zombieDamageRegion(asset, 1) == Region::torso,
            "Pelvis and torso bones must retain full base damage");
    require(viewer::zombieDamageRegion(asset, 2) == Region::head &&
            viewer::zombieDamageRegion(asset, 3) == Region::head,
            "The head and its hair descendants must receive head damage");
    for (int bone = 4; bone <= 19; ++bone)
        require(viewer::zombieDamageRegion(asset, bone) == Region::limb,
                "All mapped arm and leg chains, including hands, fingers, feet and toes, must count as limbs");
    require(viewer::zombieDamageRegion(asset, -1) == Region::torso &&
            viewer::zombieDamageRegion(asset, 20) == Region::torso &&
            viewer::zombieDamageRegion(asset, 99) == Region::torso,
            "Proxy, unmapped and unavailable bones must preserve the torso fallback");
    require(viewer::zombieDamageRegion(asset, -1, true) == Region::head &&
            viewer::zombieDamageRegion(asset, 6, true) == Region::head,
            "An explicit head contact must retain precedence even when its bone mapping is unavailable");
    asset.ragdollBones[std::size_t(viewer::RagdollPart::upperArmLeft)] = -1;
    require(viewer::zombieDamageRegion(asset, 7) == Region::limb,
            "A partial rig must still classify fingers through its mapped lower arm");
    asset.ragdollBones[std::size_t(viewer::RagdollPart::lowerArmLeft)] = -1;
    require(viewer::zombieDamageRegion(asset, 7) == Region::torso,
            "A chain without a mapped limb ancestor must retain ordinary damage");
    asset.skeleton[20].parent = 20;
    require(viewer::zombieDamageRegion(asset, 20) == Region::torso,
            "Cyclic unmapped ancestry must terminate with the torso fallback");
}

void anatomicalContacts() {
    const viewer::CollisionWorld world(viewer::Model{});
    const glm::vec3 direction(0, 0, -1);
    // The fixture has no joint colliders: each case exercises ordinary health
    // damage rather than the separate dismemberment policy.
    for (const int bone : {1, 2, 6, 14}) {
        const float multiplier = bone == 2 ? 2.f : bone == 1 ? 1.f : .5f;
        auto prototype = anatomicalTarget();
        const auto center = glm::vec3(prototype.assets[0].skeleton[std::size_t(bone)].referenceWorld[3]);
        const glm::vec3 origin(center.x, center.y, 0);
        for (const auto caliber : {viewer::ShotCaliber::low, viewer::ShotCaliber::high}) {
            auto direct = anatomicalTarget();
            require(direct.shoot(origin, direction, 0, caliber), "A standalone shot must hit the selected anatomical capsule");
            const float amount = (caliber == viewer::ShotCaliber::low ? .1f : .2f) * multiplier;
            require(direct.damage().injury(0) && std::abs(direct.damage().injury(0)->health - (1 - amount)) < 1e-6f,
                    "Standalone firearm queries must preserve the contacted bone through regional damage");
        }
        for (const auto override : {std::optional<float>{}, std::optional<float>(.037f)}) {
            auto reported = anatomicalTarget();
            const auto trace = reported.traceShot(0, reported.instances[0], origin, direction, 0);
            require(trace && trace->claim.bone == bone && trace->claim.joint == -1,
                    "Reported contacts must identify the selected body bone without claiming a joint");
            require(reported.applyReportedShot(trace->claim, origin, direction, 0, world, viewer::ShotCaliber::low, 0, override),
                    "A reported firearm or configured melee contact must apply to the selected capsule");
            const float amount = override.value_or(.1f) * multiplier;
            require(reported.damage().injury(0) && std::abs(reported.damage().injury(0)->health - (1 - amount)) < 1e-6f,
                    "Reported firearms and configured melee contacts must share regional damage");
        }
        auto blunt = anatomicalTarget();
        const auto trace = blunt.traceMeleeBody(0, origin, origin + direction * 4.f, 0);
        require(trace && trace->claim.bone == bone && trace->claim.joint == -1,
                "Finite melee queries must preserve the selected anatomical bone");
        require(blunt.applyBluntHit(trace->claim, origin + direction * trace->distance, direction, .037f, 0, world) &&
                blunt.damage().injury(0) && std::abs(blunt.damage().injury(0)->health - (1 - .037f * multiplier)) < 1e-6f,
                "Continuous blunt contacts must apply the same head, torso and limb multipliers");
    }
}

void injuryRecordsAndDeath() {
    using viewer::ShotCaliber;
    viewer::ZombieDamage damage;
    require(!damage.injury(42), "An untouched zombie must have no injury record");
    require(damage.hit(42, ShotCaliber::low, false) == .9f, "First injury starts at 1.0 health and applies the hit");
    require(damage.hit(42, ShotCaliber::high, false) == .7f, "High caliber removes 20% health from the same record");
    require(damage.hit(42, ShotCaliber::low, true) == .5f, "Low-caliber headshots remove 20% health");
    require(damage.hit(42, ShotCaliber::high, true) == .1f, "High-caliber headshots remove 40% health");
    require(damage.hit(7, ShotCaliber::low, false) == .9f && damage.injury(42)->health == .1f,
            "Stable IDs own independent injury records");
    require(damage.hit(42, ShotCaliber::high, true) == 0, "Overkill must clamp health to zero");
    damage.remove(42);
    require(!damage.injury(42) && damage.injury(7)->health == .9f, "Death cleanup must remove only its own record");

    for (const auto caliber : {ShotCaliber::low, ShotCaliber::high}) {
        for (const bool headshot : {false, true}) {
            auto layer = target();
            layer.behaviors.create(0, 0, glm::vec3(layer.instances[0].restRoot[3]));
            const float height = headshot ? 1.65f : .9f;
            const int damagePerHit = (caliber == ShotCaliber::low ? 1 : 2) * (headshot ? 2 : 1);
            int health = 10;
            while (health > 0) {
                require(layer.shoot({0, height, 0}, {0, 0, -1}, 0, caliber), "Each living hit must register");
                health = std::max(0, health - damagePerHit);
                if (health > 0) {
                    require(!layer.instances[0].ragdoll && layer.behaviors.contains(0),
                            "Nonlethal hits must preserve living behavior");
                    require(layer.damage().injury(0) && layer.damage().injury(0)->health == float(health) / 10,
                            "Each hit must update the same injury record");
                    layer.rebuildSpatialIndex();
                    require(layer.damage().injury(0)->health == float(health) / 10, "Index rebuild must preserve injuries");
                }
            }
            require(layer.instances[0].physicsRagdoll && !layer.behaviors.contains(0) &&
                    !layer.damage().injury(0), "Only death starts physics, removes behavior and erases the injury");
            require(!layer.shoot({0, height, 0}, {0, 0, -1}) && !layer.damage().injury(0),
                    "Shooting a corpse must not recreate an injury record");
        }
    }
}

void continuousBluntDamage() {
    viewer::ZombieDamage damage;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (const float amount : {0.f, -.1f, nan, std::numeric_limits<float>::infinity()})
        require(damage.hit(0, amount) == 1 && !damage.injury(0),
                "Zero and invalid impacts must not allocate or mutate an injury");
    require(std::abs(damage.hit(0, .003f) - .997f) < 1e-6f,
            "A light blunt impact must retain damage below a tenth of health");
    require(std::abs(damage.hit(0, .06f, true) - .877f) < 1e-6f,
            "Blunt head contacts must retain continuous damage and the head multiplier");
    require(std::abs(damage.hit(0, viewer::ShotCaliber::low, false) - .777f) < 1e-6f,
            "A later bullet must subtract its damage without erasing fractional blunt wounds");
    require(std::abs(damage.hit(0, 0.f) - .777f) < 1e-6f,
            "A zero impact must also preserve an existing injury");

    auto layer = target();
    const viewer::CollisionWorld world(viewer::Model{});
    viewer::ZombieHitClaim claim; claim.zombie = 0; claim.point = {0, .9f, 0};
    const glm::vec3 point(0, .9f, -3), direction(-1, 0, 0);
    require(!layer.applyBluntHit(claim, point, direction, 0, 0, world) && !layer.damage().injury(0),
            "A zero authoritative contact must leave a living target untouched");
    require(layer.applyBluntHit(claim, point, direction, .037f, 0, world) &&
            std::abs(layer.damage().injury(0)->health - .963f) < 1e-6f && !layer.instances[0].ragdoll,
            "Blunt contacts must apply their actual damage without early ragdoll activation");
    require(layer.behaviors.find(0) && layer.behaviors.find(0)->state == viewer::ZombieState::looking &&
            layer.behaviors.find(0)->lookDirection == glm::vec2(1, 0) && !layer.wounds().find(0),
            "A surviving blunt hit must provoke the ordinary reaction without bullet cavities");
    require(!layer.applyBluntHit(claim, point + glm::vec3(10, 0, 0), direction, 1, 0, world) &&
            std::abs(layer.damage().injury(0)->health - .963f) < 1e-6f,
            "An implausible target contact must not apply damage");
    claim.headshot = true;
    require(layer.applyBluntHit(claim, point, direction, .05f, 0, world) &&
            std::abs(layer.damage().injury(0)->health - .863f) < 1e-6f,
            "Authoritative head contacts must use the ordinary head multiplier");
    require(layer.applyBluntHit(claim, point, direction, 1, 0, world) && layer.instances[0].ragdoll &&
            layer.instances[0].physicsRagdoll && layer.instances[0].severedJoint == -1 &&
            !layer.behaviors.contains(0) && !layer.damage().injury(0) && !layer.wounds().find(0),
            "A lethal blunt contact must clean up living state without severing or opening wounds");
    require(!layer.applyBluntHit(claim, point, direction, 1, 0, world) && !layer.damage().injury(0),
            "A corpse must not reacquire a living injury record");
}

void configuredContactDamage() {
    auto layer = target();
    const viewer::CollisionWorld world(viewer::Model{});
    const glm::vec3 origin(0, .9f, 0), direction(0, 0, -1);
    const auto trace = layer.traceMeleeBody(0, origin, {0, .9f, -4}, 0);
    require(bool(trace), "Configured contact fixture must intersect a living body");
    for (const float damage : {0.f, -.1f, 1.1f, std::numeric_limits<float>::quiet_NaN()})
        require(!layer.applyReportedShot(trace->claim, origin, direction, 0, world, viewer::ShotCaliber::high, 0, damage) &&
                !layer.damage().injury(0) && layer.bloodMist().sample(0).empty(),
                "Invalid configured damage must be rejected before applying hit effects");
    require(layer.applyReportedShot(trace->claim, origin, direction, 0, world, viewer::ShotCaliber::high, 0, .037f) &&
            std::abs(layer.damage().injury(0)->health - .963f) < 1e-6f && layer.bloodMist().sample(0).size() == 1,
            "Configured native contacts must honor fractional damage while preserving their existing hit effects");
}

void missesAndExplosions() {
    auto layer = target();
    require(!layer.shoot({3, .9f, 0}, {0, 0, -1}) && !layer.damage().injury(0),
            "A miss must not create an injury record");
    require(!layer.shoot({0, .9f, 0}, {0, 0, 0}) && !layer.damage().injury(0),
            "An invalid ray must not create an injury record");
    viewer::Model model;
    viewer::Primitive wall;
    for (const auto p : {glm::vec3(-2, 0, -1), {2, 0, -1}, {2, 3, -1}, {-2, 3, -1}}) {
        viewer::Vertex vertex; vertex.position = p; wall.vertices.push_back(vertex);
    }
    wall.indices = {0, 1, 2, 0, 2, 3};
    model.primitives.push_back(wall); model.draws.push_back({});
    const viewer::CollisionWorld blocked(model), clear(viewer::Model{});
    require(!layer.shootWithOcclusion({0, .9f, 0}, {0, 0, -1}, 0, blocked) && !layer.damage().injury(0),
            "A blocked hit must not create an injury record");
    require(layer.shoot({0, .9f, 0}, {0, 0, -1}), "Injury setup must hit");
    require(!layer.shootWithOcclusion({0, .9f, 0}, {0, 0, -1}, 0, blocked) &&
            layer.damage().injury(0)->health == .9f, "Blocked shots must preserve existing health");
    require(layer.explode({0, .9f, -2}, 5, 0, clear) == 1 && !layer.damage().injury(0),
            "Grenade deaths must also erase existing injury records");
}

void damageLooking() {
    using viewer::ZombieState;
    auto& clock = viewer::SimulationClock::instance(); clock.reset();
    const viewer::CollisionWorld clear(viewer::Model{});
    for (const bool active : {false, true}) {
        auto layer = target();
        if (active) layer.behaviors.create(0, 0, {0, 0, -3});
        require(layer.shoot({3, .9f, -3}, {-1, 0, 0}), "Side body hit must damage an idle zombie");
        const auto* behavior = layer.behaviors.find(0);
        require(behavior && behavior->state == ZombieState::looking && behavior->lookDirection == glm::vec2(1, 0),
                "A surviving idle hit must create normal looking toward the source, even without a prior entry");
        require(layer.instances[0].heardNoiseRevision == 0, "Damage must not masquerade as a hearing event");
        for (int step = 0; step < 11; ++step) {
            clock.advance(.1); layer.chase(.1f, {-10, 0, -10}, clear);
        }
        require(layer.behaviors.find(0)->state == ZombieState::idle && layer.instances[0].restRoot[2].x > .999f &&
                glm::vec3(layer.instances[0].restRoot[3]) == glm::vec3(0, 0, -3),
                "Damage looking must finish the ordinary turn in place and return to idle");
    }
    auto visible = target();
    require(visible.shoot({3, .9f, -3}, {-1, 0, 0}), "Visible attacker fixture must hit");
    visible.chase(.1f, {0, 0, 7}, clear);
    require(visible.behaviors.find(0)->state == ZombieState::chasing,
            "A normal full sighting must interrupt damage looking with pursuit");

    auto chasing = target();
    auto& behavior = chasing.behaviors.create(0, 0, {0, 0, -3});
    behavior.state = ZombieState::chasing; behavior.target = {8, 0, -3};
    require(chasing.shoot({3, .9f, -3}, {-1, 0, 0}) && behavior.state == ZombieState::chasing &&
            behavior.target == glm::vec3(8, 0, -3), "A surviving hit must not interrupt an existing pursuit");

    auto disabled = target(); disabled.setPerceptionEnabled(false);
    require(disabled.shoot({3, .9f, -3}, {-1, 0, 0}) && disabled.behaviors.entries().empty(),
            "Damage must keep globally disabled AI disabled");
}

void configuredPellets() {
    viewer::Weapons weapons(VIEWER_WEAPON_CONFIGS, VIEWER_INVENTORY);
    for (const auto slot : {0u, 1u, 2u, 3u}) {
        weapons.equip(slot);
        require(weapons.equipped().config.caliber == (slot == 3 ? viewer::ShotCaliber::high : viewer::ShotCaliber::low),
                "Pistol, SMG and shotgun pellets are low caliber; sniper is high caliber");
    }
    weapons.equip(2);
    const auto& config = weapons.equipped().config;
    const auto directions = viewer::weaponShotDirections(config, {0, 0, -1});
    require(directions.size() == 8 && config.spreadDegrees == 4, "Shotgun retains eight pellets at four degrees");
    auto layer = target(2);
    const viewer::CollisionWorld clear(viewer::Model{});
    for (std::size_t pellet = 0; pellet < directions.size(); ++pellet) {
        require(layer.shootWithOcclusion({0, .9f, 0}, directions[pellet], 0, clear, config.caliber),
                "Every close body pellet must independently register on the same zombie");
        require(!layer.instances[0].ragdoll && layer.damage().injury(0)->health == float(9 - int(pellet)) / 10,
                "Each shotgun pellet must remove exactly one HP without deduplicating the target");
    }
    require(layer.damage().injury(0)->health == .2f, "Eight body pellets must leave 20% health");
    auto head = target(1);
    for (int pellet = 0; pellet < 4; ++pellet) {
        require(head.shoot({0, 1.65f, 0}, directions[pellet], 0, config.caliber), "Close head pellet must hit");
        require(head.damage().injury(0)->health == float(8 - 2 * pellet) / 10, "Pellet headshots must double one base damage");
    }
    require(head.shoot({0, 1.65f, 0}, directions[4], 0, config.caliber) && head.instances[0].ragdoll &&
            !head.damage().injury(0), "Fifth pellet headshot must kill and erase the record");
}
}

int main() {
    try {
        injuryRecordsAndDeath(); damageRegions(); anatomicalContacts(); continuousBluntDamage();
        configuredContactDamage(); missesAndExplosions(); damageLooking(); configuredPellets();
        std::cout << "Zombie damage tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
