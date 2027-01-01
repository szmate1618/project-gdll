#include "grenades.hpp"
#include "fire_effects.hpp"
#include "inventory/item_config.hpp"
#include "inventory/item_mass.hpp"
#include "inventory/inventory_config.hpp"
#include "weapon_reload.hpp"
#include "physics_world.hpp"
#include "physics_scene.hpp"
#include "box_layer.hpp"
#include "door_layer.hpp"
#include "collision_world.hpp"
#include "zombie_layer.hpp"
#include "vehicle_layer.hpp"
#include "interior_fixture.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
viewer::Model room() {
    viewer::Model model;
    model.materials.push_back({});
    interior_fixture::quad(model, {-30, 0, -30}, {-30, 0, 30}, {30, 0, 30}, {30, 0, -30}, "terrain");
    interior_fixture::quad(model, {-10, 0, -3}, {10, 0, -3}, {10, 5, -3}, {-10, 5, -3}, "wall");
    interior_fixture::bounds(model);
    return model;
}
struct Fixture {
    viewer::Model model = room();
    std::shared_ptr<viewer::PhysicsWorld> physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer boxes{physics};
    viewer::DoorLayer doors{viewer::prepareDoorPanels(model), physics};
    viewer::CollisionWorld world{model, {}, &doors};
    viewer::PhysicsScene scene{physics, world, model.boundsMin, model.boundsMax};
    viewer::Grenades grenades{physics};
    Fixture() { world.setBoxes(&boxes); }
    void step(double now) {
        scene.prepare(boxes); grenades.prepare(scene, doors);
        physics->step(1.0f / 60); grenades.update(now, world);
    }
};

void submergedThrow() {
    auto model = room();
    interior_fixture::quad(model, {-20,3,-20}, {-20,3,20}, {20,3,20}, {20,3,-20}, "water_surface_test");
    interior_fixture::bounds(model);
    viewer::CollisionWorld world(model);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::PhysicsScene scene(physics,world,model.boundsMin,model.boundsMax);
    scene.ensureNear(model.boundsMin,model.boundsMax);
    viewer::Grenades grenades(physics);
    require(grenades.throwFrom({0,2,0},{1,0,0},{},0,{5,2,14,viewer::GrenadeKind::he},.45f,world),
            "Failed to drop a grenade in water");
    for (int i=0; i<120; ++i) physics->step(1.f/60);
    const auto sinking = grenades.poses().front().center;
    require(sinking.x>.1f && sinking.x<4 && sinking.y>.3f && sinking.y<1.6f,
            "Immersed grenade did not lose forward speed and sink gradually");
    for (int i=120; i<285; ++i) physics->step(1.f/60);
    const auto center = grenades.poses().front().center;
    require(center.x>.1f && center.x<4 && center.y>.02f && center.y<.15f,"Water did not slow and sink the thrown grenade");
    grenades.update(6,world);
    physics->step(1.f/60);
    require(grenades.poses().empty(),"Expired grenade kept a submerged body");
    // Give the bottle a short, fast impact. A long descent under drag can
    // settle below the rigid body's hit-event speed threshold.
    require(grenades.throwFrom({0,.6f,0},{0,-1,0},{},6,{30,0,14,viewer::GrenadeKind::molotov},.8f,world),
            "Failed to drop a bottle in water");
    for (int i=1; i<=300 && !grenades.poses().empty(); ++i) {
        physics->step(1.f/60);
        grenades.update(6+i/60.,world);
        require(grenades.molotovImpacts(6+i/60.).empty(),"Submerged bottle generated a fire event");
    }
    require(grenades.poses().empty(),"Doused bottle did not break on the bottom");
    viewer::FireEffects fire;
    viewer::FireScene wet{world,physics};
    const viewer::MolotovImpact impact{1,{0,.2f,0},{0,-1,0},0};
    fire.receive({impact},0,0,0,wet);
    require(!fire.hasEffects(0),"Remote impact ignited a submerged surface");
    Fixture dry;
    fire.receive({{2,impact.position,impact.direction,0}},1,1,1,{dry.world,dry.physics});
    require(fire.hasEffects(1),"Dry floor did not ignite");
    fire.update(1.1,wet);
    require(!fire.hasEffects(1.1),"Existing fire patches survived immersion");
}

void molotovImpacts() {
    for (const float power : {0.f,1.f}) {
        Fixture f;
        const viewer::GrenadeConfig config{30,0,14,viewer::GrenadeKind::molotov};
        require(f.grenades.throwFrom({0,1.7f,0},{0,0,-1},{},0,config,.8f,f.world,power),"Molotov must be throwable or droppable");
        require(f.grenades.poses().at(0).kind==viewer::GrenadeKind::molotov,"Bottle pose lost its model kind");
        b3BodyId body{};
        auto filter=b3DefaultQueryFilter(); filter.maskBits=viewer::grenadeBodyCategory;
        b3World_OverlapAABB(f.physics->id(),{{-1,0,-1},{1,3,1}},filter,
            [](b3ShapeId shape,void* context) {
                *static_cast<b3BodyId*>(context)=b3Shape_GetBody(shape); return false;
            },&body);
        require(b3Body_IsValid(body) && std::abs(b3Body_GetMass(body)-.8f)<1e-5f,
            "Dropped and thrown Molotovs must retain their 800 gram filled-bottle mass");
        double hitAt = 0;
        for (int tick=1; tick<=180; ++tick) {
            hitAt = tick/60.0;
            f.step(hitAt);
            if (f.grenades.poses().empty()) break;
        }
        const auto impacts = f.grenades.molotovImpacts(hitAt);
        require(f.grenades.poses().empty() && impacts.size()==1 && f.grenades.explosions(hitAt).empty() &&
            f.grenades.lights(hitAt).empty(),"Molotov must break on first contact without an HE blast");
        require(std::abs(glm::length(impacts[0].direction)-1)<.0001f &&
            (power==0 ? impacts[0].direction.y<-.9f : impacts[0].direction.z<-.8f),
            "Impact cone lost the incoming flight direction before the collision response");
        f.grenades.update(hitAt+.1,f.world);
        require(f.grenades.molotovImpacts(hitAt+.1).size()==1,"Broken bottle published its impact twice");
        require(f.grenades.molotovImpacts(hitAt+9.99).size()==1 && f.grenades.molotovImpacts(hitAt+10).empty(),
            "Impact history must cover the ten-second fire lifetime and then expire");
    }
}
void molotovZombieImpacts() {
    // Thirty m/s travels half a metre in a tick, completely crossing this
    // narrow animated capsule. The bottle volume must also catch grazing hits.
    for (const float offset : {0.f,.075f,.3f}) {
        Fixture f;
        viewer::ZombieLayer zombies;
        zombies.assets.emplace_back();
        auto& asset = zombies.assets[0];
        asset.skeleton.resize(1);
        asset.frameCount = 2; asset.duration = 1;
        asset.boneFrames = {glm::mat4(1),glm::mat4(1)};
        viewer::ZombieBoneCapsule capsule;
        capsule.bone = 0; capsule.a = {0,1,0}; capsule.b = {0,1.5f,0}; capsule.radius = .04f;
        zombies.capsuleAssets.resize(1);
        zombies.capsuleAssets[0].capsules.push_back(capsule);
        zombies.instances.emplace_back();
        auto& actor = zombies.instances[0];
        actor.transform = actor.restRoot = actor.restTransform = glm::translate(glm::mat4(1),glm::vec3(offset,0,-.25f));
        const viewer::GrenadeConfig config{30,0,30,viewer::GrenadeKind::molotov};
        require(f.grenades.throwFrom({0,1.2f,0},{0,0,-1},{},0,config,.8f,f.world),"Zombie bottle fixture throw failed");
        f.scene.prepare(f.boxes); f.grenades.prepare(f.scene,f.doors);
        f.physics->step(1.f/60);
        f.grenades.update(1.0/60,f.world,&zombies);
        const auto impacts = f.grenades.molotovImpacts(1.0/60);
        if (offset==.3f) {
            require(impacts.empty() && f.grenades.poses().size()==1,"Bottle broke beside an untouched zombie");
            continue;
        }
        require(impacts.size()==1 && f.grenades.poses().empty(),"Bottle passed through a zombie without breaking");
        require(std::abs(impacts[0].position.z+.25f)<.05f && impacts[0].direction.z<-.99f,
            "Zombie impact lost the surface point or incoming flight direction");
        require(!actor.ragdoll && !zombies.damage().injury(0) && f.grenades.explosions(1.0/60).empty(),
            "Bottle contact incorrectly applied bullet or explosion damage");
        if (offset==0) {
            viewer::FireEffects fire;
            viewer::FireScene scene{f.world,f.physics,&zombies};
            fire.receive(impacts,1.0/60,1.0/60,1.0/60,scene);
            require(fire.hasEffects(1.0/60),"A direct bottle hit failed to ignite the zombie surface");
            const viewer::FirePatch* attached = nullptr;
            for (const auto& patch : fire.patches())
                if (patch.active && patch.contact.attachment==viewer::FireAttachment::zombie) attached = &patch;
            require(attached,"A direct bottle hit left no fire attached to the zombie");
            const auto point = attached->contact.point;
            actor.transform = glm::translate(glm::mat4(1),glm::vec3(1,0,0))*actor.transform;
            fire.update(2.0/60,scene);
            require(glm::distance(attached->contact.point,point+glm::vec3(1,0,0))<.001f,
                "Flames from the bottle hit failed to follow the zombie bone");
        }
        f.grenades.update(2.0/60,f.world,&zombies);
        require(f.grenades.molotovImpacts(2.0/60).size()==1,"Zombie contact duplicated its impact");
    }
}
void molotovZombieCover() {
    Fixture f;
    viewer::ZombieLayer zombies;
    zombies.assets.emplace_back();
    for (const auto feet : {glm::vec3(0,0,-.8f),{0,0,-4}}) {
        auto& actor = zombies.instances.emplace_back();
        actor.transform = actor.restRoot = actor.restTransform = glm::translate(glm::mat4(1),feet);
    }
    zombies.instances[0].removed = true;
    require(f.grenades.throwFrom({0,1.2f,0},{0,0,-1},{},0,{30,0,30,viewer::GrenadeKind::molotov},.8f,f.world),
        "Covered zombie bottle fixture throw failed");
    double now = 0;
    for (int tick=1; tick<=20 && !f.grenades.poses().empty(); ++tick) {
        now = tick/60.0;
        f.scene.prepare(f.boxes); f.grenades.prepare(f.scene,f.doors);
        f.physics->step(1.f/60); f.grenades.update(now,f.world,&zombies);
    }
    const auto impacts = f.grenades.molotovImpacts(now);
    // Physics contact points can include a few centimetres of solver penetration.
    require(impacts.size()==1 && std::abs(impacts[0].position.z+3)<.05f,
        "Removed or covered zombies stole the bottle impact from the wall");
}
void thrownBottleMass() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory = viewer::loadPlayerInventory(root);
    viewer::Weapons weapons(root/"storage/weapons", root/"inventory.toml", true);
    viewer::WeaponReload reload;
    require(weapons.equip(5), "Could not equip a Molotov");
    const auto config = weapons.equipped().config.grenade.value();
    double now = 0;
    for (const float litres : {.75f, .33f, .01f}) {
        Fixture f;
        const auto id = weapons.equipped().itemId;
        require(inventory.setLiquidFill(id, litres), "Could not set the selected bottle's fuel");
        const auto before = inventory.carriedMassKg();
        weapons.trigger(true);
        const auto result = weapons.fireAttempt(now, inventory, reload, [&](float power, float massKg) {
            return f.grenades.throwFrom({0, 1.7f, 0}, {0, 0, -1}, {}, now, config, massKg, f.world, power);
        });
        require(result == viewer::WeaponFireResult::fired && !inventory.owns(id) && !weapons.carriedWeapon(id),
                "Only the launched bottle should be spent");
        auto filter = b3DefaultQueryFilter();
        filter.maskBits = viewer::grenadeBodyCategory;
        const auto ray = b3World_CastRayClosest(f.physics->id(), {0, 1.7f, 1}, {0, 0, -2}, filter);
        require(ray.hit, "Launched bottle did not enter physics");
        const auto mass = b3Body_GetMass(b3Shape_GetBody(ray.shapeId));
        require(std::abs(mass - (.245f + .74f * litres)) < 1e-5f &&
                std::abs(before - inventory.carriedMassKg() - mass) < .0001f,
                "Flight must carry away the exact mass of the shell and remaining fuel");
        now += 10;
        if (reload.pending()) require(reload.update(weapons, inventory, now) == 1, "Could not draw the next bottle");
        require(std::abs(before - inventory.carriedMassKg() - mass) < .0001f,
                "Retrieving the next bottle must not remove any more mass");
    }
    require(!weapons.state(5).owned && !reload.pending() && weapons.slot() == viewer::handlingSlot,
            "The third launch must leave no empty Molotov weapon");
}
void launchPower() {
    const auto item = viewer::loadItem(std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/weapons", "he_grenade");
    const auto& config = item.gameplay().grenade.value();
    for (const float power : {0.f, .5f, 1.f}) {
        Fixture f;
        require(f.grenades.throwFrom({0, 1.7f, 0}, {0, 0, -1}, {1, 0, 0}, 10, config, viewer::itemMassKg(item, 0), f.world, power),
                "Drop and charged throw must create a body");
        b3BodyId body{};
        auto filter = b3DefaultQueryFilter(); filter.maskBits = viewer::grenadeBodyCategory;
        b3World_OverlapAABB(f.physics->id(), {{-1, 0, -1}, {1, 3, 1}}, filter,
            [](b3ShapeId shape, void* context) {
                *static_cast<b3BodyId*>(context) = b3Shape_GetBody(shape); return false;
            }, &body);
        require(b3Body_IsValid(body), "Charged grenade must enter the shared physics world");
        const float mass = b3Body_GetMass(body);
        require(std::abs(mass - .45f) < 1e-5f, "HE grenade flight mass changed");
        require(std::abs(mass - viewer::itemMassKg(item, 0)) < 1e-5f,
                "HE grenade mass must match in inventory and in flight");
        const auto velocity = b3Body_GetLinearVelocity(body);
        require(velocity.x == 1 && velocity.y == 2 * power && velocity.z == -14 * power,
                "Charge must scale forward and upward launch velocity while preserving player movement");
        f.grenades.update(12.999, f.world);
        require(f.grenades.poses().size() == 1, "Charging must not shorten the fuse");
        f.grenades.update(13, f.world);
        require(f.grenades.poses().empty(), "Drops and throws must detonate after the normal fuse");
    }
}

void collisionAndFuse() {
    Fixture f;
    require(!f.grenades.canThrow({0, 1, -2.99f}, f.world), "Cannot spawn a grenade intersecting a nearby wall");
    require(!f.grenades.throwFrom({0, 1.7f, 0}, {0, 0, -1}, {}, 0, {3, 8, 30}, 0, f.world) &&
            f.grenades.poses().empty(), "A massless grenade must never enter physics");
    require(f.grenades.throwFrom({0, 1.7f, 0}, {0, 0, -1}, {0, 0, 0}, 0, {3, 8, 30}, .45f, f.world), "Throw must create a body");
    bool bounced = false;
    float previousZ = 0;
    for (int i = 1; i <= 150; ++i) {
        f.step(i / 60.0);
        const auto p = f.grenades.poses().at(0).center;
        require(p.z > -3 && p.y > .02f, "Fast grenade must collide with the streamed wall and floor");
        bounced |= previousZ < -2 && p.z > previousZ;
        previousZ = p.z;
    }
    require(bounced, "Grenade must bounce off the wall using shared rigid-body physics");
    f.grenades.update(2.999, f.world);
    require(f.grenades.poses().size() == 1 && f.grenades.explosions(2.999).empty(), "Fuse must not detonate early");
    f.grenades.update(3, f.world);
    require(f.grenades.poses().empty() && f.grenades.explosions(3).size() == 1, "Fuse removes the body and publishes one explosion");
    const auto light = f.grenades.lights(3);
    require(light.size() == 1 && light[0].color.r > 20 && light[0].range == 12, "Explosion reuses a stronger fading point light");
    require(f.grenades.lights(3.1).at(0).color.r < light[0].color.r && f.grenades.lights(3.2).empty(), "Explosion light fades to zero");
    f.grenades.update(3.1, f.world);
    require(f.grenades.explosions(3.1).size() == 1, "Expired grenades cannot explode twice");
    f.grenades.update(4.1, f.world);
    require(f.grenades.explosions(4.1).empty(), "Old explosion events must be retired");
}

void propCollisionAndBlast() {
    Fixture f;
    // An 8 kg prop moves visibly; a 55 kg crate mostly reflects the 450 g grenade.
    f.boxes.add({0, .2f, 0}, {.4f, .4f, .4f});
    require(f.grenades.throwFrom({0, .15f, 2}, {0, 0, -1}, {0, 0, 0}, 0, {3, 8, 14}, .45f, f.world), "Throw toward box");
    for (int i = 1; i < 45; ++i) f.step(i / 60.0);
    require(f.boxes.pose(0).center.z < -.005f, "Grenade must transfer collision momentum to an existing box");

    Fixture blast;
    const auto exposed = blast.boxes.add({2, .5f, 0}, {1, 1, 1});
    const auto shielded = blast.boxes.add({0, .5f, -4.5f}, {1, 1, 1});
    require(blast.grenades.throwFrom({0, 1, 0}, {1, 0, 0}, {0, 0, 0}, 0, {.2f, 8, .01f}, .45f, blast.world), "Arm blast fixture");
    blast.grenades.update(.21, blast.world);
    require(blast.boxes.velocity(exposed).x > 1, "An exposed prop receives an outward explosion impulse");
    const auto spin = b3Body_GetAngularVelocity(b3Shape_GetBody(blast.boxes.colliderShape(exposed,0)));
    require(std::abs(spin.z) > .1f, "An off-center explosion must spin the exposed prop");
    require(glm::length(blast.boxes.velocity(shielded)) < .001f, "A wall must shield props from blast impulses");
}

void treeRebounds() {
    for (const float speed : {14.0f, 30.0f}) for (const float height : {1.3f, 8.0f}) {
        auto model = room();
        auto physics = std::make_shared<viewer::PhysicsWorld>();
        viewer::DoorLayer doors(viewer::prepareDoorPanels(model), physics);
        viewer::CollisionWorld world(model, {{{0, 0, -1.5f}, .25f, 12}, {{50, 0, 50}, .3f, 10}});
        viewer::PhysicsScene scene(physics, world, model.boundsMin, model.boundsMax);
        viewer::Grenades grenade(physics);
        require(grenade.throwFrom({0, height, 0}, {0, 0, -1}, {0, 0, 0}, 0, {3, 8, speed}, .45f, world), "Throw toward trunk");
        scene.ensureNear(model.boundsMin, model.boundsMax);
        const auto before = b3World_GetCounters(physics->id()).bodyCount;
        float previousZ = 0;
        bool bounced = false;
        for (int i = 1; i <= 30; ++i) {
            grenade.prepare(scene, doors); physics->step(1.0f / 60);
            grenade.update(i / 60.0, world);
            const auto p = grenade.poses().at(0).center;
            require(p.z > -1.5f, "Fast grenade must not tunnel through the trunk");
            if (speed == 14) require(p.z > -1.25f, "Normal-speed throw must remain outside the trunk");
            bounced |= previousZ < -.8f && p.z > previousZ;
            previousZ = p.z;
        }
        require(bounced, "Grenade must rebound from the trunk's rounded collider");
        require(b3World_GetCounters(physics->id()).bodyCount == before, "Tree rebounds must not create any Box3D trunk bodies");

        viewer::Grenades miss(physics);
        require(miss.throwFrom({1, height, 0}, {0, 0, -1}, {0, 0, 0}, 0, {3, 8, 14}, .45f, world), "Throw beside trunk");
        for (int i = 0; i < 9; ++i) {
            miss.prepare(scene, doors); physics->step(1.0f / 60);
            miss.update((i + 31) / 60.0, world);
        }
        require(miss.poses().at(0).center.z < -1.6f, "A throw beside the trunk must stay clear of the rendering-only canopy");
    }
}

void treeReflection() {
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    const viewer::CollisionWorld world({}, {{{0, 0, 0}, .25f, 12}});
    viewer::Grenades grenade(physics);
    require(grenade.throwFrom({.5f, 1.3f, 0}, {-1, 0, 0}, {}, 0, {3, 8, 14}, .45f, world), "Set up reflection fixture");
    b3BodyId body{};
    auto filter = b3DefaultQueryFilter(); filter.maskBits = viewer::grenadeBodyCategory;
    b3World_OverlapAABB(physics->id(), {{-1, 0, -1}, {1, 2, 1}}, filter,
        [](b3ShapeId shape, void* context) {
            *static_cast<b3BodyId*>(context) = b3Shape_GetBody(shape); return false;
        }, &body);
    require(b3Body_IsValid(body), "Reflection fixture must find the live grenade body");
    b3Body_SetTransform(body, {.3f, 1.3f, 0}, b3Quat_identity);
    b3Body_SetLinearVelocity(body, {-10, 3, 7});
    grenade.update(.1, world);
    auto velocity = b3Body_GetLinearVelocity(body);
    require(std::abs(velocity.x - 3.5f) < 1e-5f && velocity.y == 3 && velocity.z == 7,
            "A side impact must reverse/dampen inward speed while preserving vertical and tangent speed");
    require(b3Body_GetPosition(body).x > .34f, "Reflection must separate the grenade from the trunk");
    // Already separating overlaps must be moved out without reversing again.
    b3Body_SetTransform(body, {.3f, 1.3f, 0}, b3Quat_identity);
    grenade.update(.2, world);
    require(b3Body_GetLinearVelocity(body).x == velocity.x, "Separating grenades must not rebound back into the trunk");
    b3Body_SetTransform(body, {0, 12.05f, 0}, b3Quat_identity);
    b3Body_SetLinearVelocity(body, {2, -10, 3});
    grenade.update(.3, world);
    velocity = b3Body_GetLinearVelocity(body);
    require(velocity.x == 2 && std::abs(velocity.y - 3.5f) < 1e-5f && velocity.z == 3,
            "A rounded trunk cap must rebound vertically with tangent speed preserved");
    require(b3Body_GetPosition(body).y > 12.09f, "Endcap reflection must clear the rounded trunk top");
}

void zombieBlast() {
    Fixture f;
    viewer::ZombieLayer zombies;
    zombies.attachPhysics(f.physics);
    zombies.assets.emplace_back();
    for (const auto feet : {glm::vec3(2, 0, 0), {7.99f, 0, 0}, {8.01f, 0, 0}, {0, 0, -4.5f}}) {
        viewer::ZombieInstance instance;
        instance.transform = instance.restRoot = instance.restTransform = glm::translate(glm::mat4(1), feet);
        zombies.instances.push_back(instance);
    }
    require(zombies.explode({0, .9f, 0}, 8, 0, f.world) == 2, "Blast kills exposed zombies inside its lethal radius");
    require(zombies.instances[0].ragdoll && zombies.instances[1].ragdoll &&
            !zombies.instances[2].ragdoll && !zombies.instances[3].ragdoll,
            "Range boundaries and wall cover must protect zombies");
    require(zombies.explode({0, .9f, 0}, 8, 0, f.world) == 0, "Dead zombies must not be activated twice");
}
void vehicleBlast() {
    // Parked and already active cars receive the same single total-mass kick.
    for (const bool alreadyActive : {false,true}) {
        Fixture f;
        viewer::VehicleLayer cars(f.physics);
        cars.add({3,.8f,0}); cars.add({0,.8f,-5.5f}); cars.add({12,.8f,0});
        f.world.setVehicles(&cars);
        if (alreadyActive) cars.setDriven(0,true);
        require(f.grenades.throwFrom({0,1,0},{1,0,0},{},0,{.2f,8,.01f},.45f,f.world),"Arm vehicle blast fixture");
        const auto center = f.grenades.poses().at(0).center;
        const auto offset = cars.pose(0).chassis.center - center;
        const auto expected = glm::normalize(offset + glm::vec3(0,.35f,0)) *
            (cars.config(0).weightKg / (cars.config(0).weightKg - 100.f)) * 8.f * (1-glm::length(offset)/8.f);
        f.grenades.update(.19,f.world,nullptr,0,&cars);
        require(cars.simulating(0) == alreadyActive,"A grenade woke a car before detonation");
        f.grenades.update(.21,f.world,nullptr,0,&cars);
        require(cars.simulating(0) && glm::distance(cars.velocity(0),expected) < .001f,
                "Blast did not wake an exposed car with exactly one total-mass impulse");
        const auto side = cars.pose(0).chassis.center + glm::vec3(1,0,0);
        require(glm::distance(cars.pointVelocity(0,side), cars.pointVelocity(0,side-glm::vec3(2,0,0))) > .1f,
                "An off-center blast must rotate the chassis");
        require(!cars.simulating(1) && !cars.simulating(2),"Blast activated a shielded or out-of-range car");
        require(cars.pose(0).damage.bits && !cars.pose(1).damage.bits && !cars.pose(2).damage.bits,
                "Blast damage ignored vehicle exposure");
        const auto velocity = cars.velocity(0);
        f.grenades.update(.3,f.world,nullptr,0,&cars);
        require(cars.velocity(0) == velocity,"An expired grenade applied its vehicle impulse twice");
        cars.setDriven(0,false);
        f.scene.ensureNear(f.model.boundsMin,f.model.boundsMax);
        for (int frame=0;frame<600;++frame) f.physics->step(1.f/60,[&](float dt) {
            cars.beforeStep(dt);
        });
        require(cars.simulatedCars().empty(),"Blast-activated cars did not settle back to static physics");
    }
}
}
int main() {
    try {
        submergedThrow(); molotovImpacts(); molotovZombieImpacts(); molotovZombieCover(); thrownBottleMass(); launchPower(); collisionAndFuse(); propCollisionAndBlast(); treeRebounds(); treeReflection(); zombieBlast(); vehicleBlast();
        std::cout << "Grenade CCD, wall/floor/prop/trunk collision, fuse, blast cover and light tests passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
