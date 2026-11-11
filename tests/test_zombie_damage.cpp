#include "zombie_layer.hpp"
#include "weapons.hpp"
#include "simulation_clock.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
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
        injuryRecordsAndDeath(); continuousBluntDamage(); configuredContactDamage(); missesAndExplosions(); damageLooking(); configuredPellets();
        std::cout << "Zombie damage tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
