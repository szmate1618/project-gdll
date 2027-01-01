#include "loadout_ids.hpp"
#include "ground_items.hpp"
#include "furniture.hpp"
#include "weapon_switch.hpp"
#include "weapon_reload.hpp"
#include "action_selection.hpp"
#include "inventory_fixture.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/item_config.hpp"
#include "inventory/item_mass.hpp"
#include "collision_world.hpp"
#include "physics_scene.hpp"
#include "camera.hpp"
#include "physics_grab.hpp"
#include "collision_box.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
void compoundQueries() {
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer boxes(physics);
    viewer::BoxSpawnMotion motion; motion.mass=2;
    const std::vector<viewer::PropCollider> parts{
        {viewer::PropColliderShape::Box,{-.4f,0,0},{.1f,.2f,.1f},viewer::propMaterialId("wood"),{1,0,0,0},.25f},
        {viewer::PropColliderShape::Box,{.4f,0,0},{.1f,.2f,.1f},viewer::propMaterialId("cardboard"),{1,0,0,0},1.75f}};
    const auto index=boxes.addCompound({0,1,0},parts,motion);
    const auto original=boxes.prop(index);
    require(boxes.query({-1,0,-1},{1,2,1}).size()==1,"Compound broadphase queries must report each body once");
    require(std::abs(boxes.mass(index)-2)<1e-5f,"Compound part density changed the authored total mass");
    require(!boxes.raycast({0,1,1},{0,0,-1},2) && !boxes.blocksSight({0,1,1},{0,1,-1}) &&
        !boxes.groundAt(0,0,0,2),"The empty gap between parts must remain empty for rays, sight and ground support");
    const auto wood=boxes.raycast({-.4f,1,1},{0,0,-1},2), cardboard=boxes.raycast({.4f,1,1},{0,0,-1},2);
    require(wood && cardboard && wood->materialId==viewer::propMaterialId("wood") &&
        cardboard->materialId==viewer::propMaterialId("cardboard") && wood->normal.z>.99f,
        "Compound ray hits must retain each part's surface material and normal");
    std::vector<viewer::Contact> contacts;
    boxes.appendContacts({0,.8f,0},.05f,.3f,0,contacts);
    boxes.appendContacts(viewer::CollisionBox{{0,1,0},{.05f,.05f,.05f}},0,contacts);
    require(contacts.empty(),"Compound capsule/box contact queries must not fill the gap between parts");
    boxes.appendContacts({-.4f,.8f,0},.05f,.3f,0,contacts);
    require(!contacts.empty(),"Compound contacts missed an actual solid part");
    const auto ray=b3World_CastRayClosest(physics->id(),{-.4f,1,1},{0,0,-2},b3DefaultQueryFilter());
    require(ray.hit && ray.userMaterialId==viewer::propMaterialId("wood"),"Box3D shape queries lost authored material classification");
    const auto body=b3Shape_GetBody(ray.shapeId);
    require(b3Body_GetShapeCount(body)==2,"Each model part must create a separate physical shape on one body");
    require(std::abs(b3Body_GetLocalCenter(body).x-.3f)<1e-5f,
        "Equal-size parts with unequal authored masses must move the body's center of mass toward its heavier component");
    auto invalidMasses=parts; invalidMasses.front().massKg=0;
    bool rejected=false;
    try { boxes.replaceColliders(index,invalidMasses); } catch (const std::invalid_argument&) { rejected=true; }
    require(rejected && b3Body_GetShapeCount(body)==2 && std::abs(b3Body_GetLocalCenter(body).x-.3f)<1e-5f,
        "Partially authored replacement masses must be rejected before changing the existing physics");
    rejected=false;
    try { boxes.replaceColliders(index,parts,0); } catch (const std::invalid_argument&) { rejected=true; }
    require(rejected && boxes.mass(index)==2 && std::abs(b3Body_GetMass(body)-2)<1e-5f && b3Body_GetShapeCount(body)==2,
        "An invalid replacement total mass must leave both metadata and physical colliders unchanged");
    physics->beginCraftingHold(body);
    contacts.clear(); boxes.appendContacts({-.4f,.8f,0},.05f,.3f,0,contacts);
    boxes.appendContacts(viewer::CollisionBox{{-.4f,1,0},{.05f,.05f,.05f}},0,contacts);
    boxes.push({-.4f,.8f,.12f},.1f,.3f,{0,0,-2},.02f);
    require(contacts.empty() && !boxes.groundAt(-.4f,0,0,2) && boxes.raycast({-.4f,1,1},{0,0,-1},2),
        "A Crafting-held prop must leave support/contact queries while remaining ray selectable");
    boxes.replaceColliders(index,{{viewer::PropColliderShape::Sphere,{},glm::vec3(.3f),0}});
    require(boxes.prop(index)==original && boxes.pose(index).halfExtents==glm::vec3(.3f),
        "Replacing preview shapes must preserve the body and update its conservative envelope");
    physics->endCraftingHold(body);
    require(std::abs(boxes.mass(index)-2)<1e-5f && b3Body_GetShapeCount(body)==1,
        "Sphere preview replacement lost the body mass or left old shapes attached");
    require(!boxes.raycast({.25f,1.25f,1},{0,0,-1},2) && !boxes.groundAt(.25f,.25f,0,2),
        "Sphere narrow queries must not use the enclosing box's corner volume");
    contacts.clear();
    boxes.appendContacts(viewer::CollisionBox{{.25f,1.25f,0},{.01f,.01f,.01f}},0,contacts);
    require(contacts.empty(),"Sphere/box contacts incorrectly filled the enclosing box's corner");
    boxes.replaceColliders(index,parts);
    require(boxes.prop(index)==original && b3Body_GetShapeCount(body)==2 &&
        !boxes.raycast({0,1,1},{0,0,-1},2),"Restoring primitive parts must restore their original empty space");
}
void replicatedMassChanges() {
    viewer::ItemInventoryConfig config;
    config.name="Weighted beam"; config.type="equipment"; config.width=config.height=1;
    viewer::ItemModelConfig model; model.massKg=2;
    viewer::ItemModelPart part; part.name="left"; part.material="wood";
    part.center={-.4f,0,0}; part.size={.2f,.4f,.2f}; part.massKg=.25f; model.parts.push_back(part);
    part.name="right"; part.center.x=.4f; part.massKg=1.75f; model.parts.push_back(part);
    const auto item=viewer::Item("weighted_beam",config,{}, {"crafting"}).withModel(model);
    const auto replicaPhysics=std::make_shared<viewer::PhysicsWorld>();
    viewer::GroundItems authority(std::make_shared<viewer::PhysicsWorld>()),replica(replicaPhysics,true);
    const auto id=authority.add(item,0,{}, {0,1,0});
    auto snapshots=authority.poses(); replica.synchronize(snapshots);
    const auto prop=*replica.prop(id);
    const auto ray=b3World_CastRayClosest(replicaPhysics->id(),{-.4f,1,1},{0,0,-2},b3DefaultQueryFilter());
    require(ray.hit,"The replicated beam must expose its physical shapes to world queries");
    const auto body=b3Shape_GetBody(ray.shapeId);
    require(std::abs(b3Body_GetLocalCenter(body).x-.3f)<1e-5f && std::abs(prop.mass()-2)<1e-5f,
        "A replicated authored mass distribution must determine physical mass and center of mass");
    std::swap(model.parts[0].massKg,model.parts[1].massKg);
    snapshots[0].entry.item=item.withModel(model); replica.synchronize(snapshots);
    require(replica.prop(id)==prop && std::abs(b3Body_GetLocalCenter(body).x+.3f)<1e-5f &&
            replica.poses()[0].entry.item.inventory().model.parts[0].massKg==1.75f,
        "A mass-only snapshot edit must refresh physical inertia while retaining the existing body identity");
    model.massKg=3.5f;
    for (auto& component:model.parts) *component.massKg*=1.75f;
    snapshots[0].entry.item=item.withModel(model); replica.synchronize(snapshots);
    require(replica.prop(id)==prop && std::abs(prop.mass()-3.5f)<1e-5f &&
            std::abs(b3Body_GetLocalCenter(body).x+.3f)<1e-5f &&
            replica.poses()[0].entry.item.inventory().model.massKg==3.5f,
        "A total-mass snapshot edit must update physical mass together with the transmitted component weights");
}
void thinColliderMasses() {
    const auto directory = std::filesystem::path(VIEWER_ITEM_ROOT) / "storage/items";
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    const auto check = [&](const viewer::Item& item) {
        const auto id = ground.add(item, 0, {}, {0, 1, 0});
        require(std::abs(ground.prop(id)->mass() - viewer::itemMassKg(item, 0)) < 1e-5f,
                "Thin colliders must preserve the inventory mass");
        const auto parts = viewer::itemPartMasses(item.inventory().model);
        const auto& boxes = ground.collisionBodies();
        for (std::size_t part = 0; part < parts.size(); ++part) {
            const auto shape = boxes.colliderShape(0, part);
            require(std::abs(b3Shape_ComputeMassData(shape).mass - parts[part]) < 1e-6f,
                    "Thickening one collider must preserve each part's individual mass");
        }
        ground.erase(id);
    };
    for (const auto* name : {"baking_tray", "metal_ruler", "metal_spatula"}) check(viewer::loadItem(directory, name));
    check(viewer::furnitureItem(viewer::FurnitureKind::StockCarton));
    check(viewer::furnitureItem(viewer::FurnitureKind::ProductPacket));
}
void stackPhysicsMasses() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::GroundItems authority(physics),replica(std::make_shared<viewer::PhysicsWorld>(),true);
    const auto rounds=viewer::loadItem(root/"storage/ammo","pistol_rounds");
    const auto nails=viewer::loadItem(root/"storage/items","nail");
    const auto ammoId=authority.add(rounds,60,{}, {0,1,0});
    const auto nailId=authority.add(nails,20,{}, {1,1,0});
    require(std::abs(authority.prop(ammoId)->mass()-.72f)<1e-6f &&
            std::abs(authority.prop(nailId)->mass()-.12f)<1e-6f,
        "Generic and modeled ground stacks must weigh the sum of their contents");
    auto snapshots=authority.poses(); replica.synchronize(snapshots);
    const auto ammoProp=*replica.prop(ammoId),nailProp=*replica.prop(nailId);
    require(std::abs(ammoProp.mass()-.72f)<1e-6f && std::abs(nailProp.mass()-.12f)<1e-6f,
        "Replica creation must preserve generic and modeled stack masses");
    snapshots[0].entry.quantity=7; snapshots[1].entry.quantity=3;
    replica.synchronize(snapshots);
    require(replica.prop(ammoId)==ammoProp && replica.prop(nailId)==nailProp &&
            std::abs(ammoProp.mass()-.084f)<1e-6f && std::abs(nailProp.mass()-.018f)<1e-6f,
        "Quantity-only snapshots must refresh generic and modeled masses without replacing their bodies");
    const auto molotov=viewer::loadItem(root/"storage/weapons","molotov");
    const auto weaponId=authority.add(molotov,0,viewer::WeaponItem{5,1,0}, {2,1,0});
    const auto spareId=authority.add(molotov,0,viewer::WeaponItem{5,1,0}, {3,1,0});
    const auto secondSpareId=authority.add(molotov,0,viewer::WeaponItem{5,1,0}, {4,1,0});
    require(std::abs(authority.prop(weaponId)->mass()-.8f)<1e-6f &&
            std::abs(authority.prop(spareId)->mass()+authority.prop(secondSpareId)->mass()-1.6f)<1e-6f,
        "Dropped Molotovs must use the same realistic unit weight as spare bottles");
    const auto count=authority.count();
    bool rejected=false;
    try { authority.add(rounds,0,{}, {4,1,0}); } catch (const std::invalid_argument&) { rejected=true; }
    require(rejected && authority.count()==count,
        "An empty stack must not create a body using the generic crate mass fallback");
}
void boundGroundWeapons() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory = viewer::loadPlayerInventory(root);
    viewer::Weapons weapons(root/"storage/weapons", root/"inventory.toml", true);
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    viewer::CollisionWorld clear(viewer::Model{});
    const auto foreign = ground.add(*inventory.find(loadoutId("pistol")), 0, viewer::WeaponItem{0, 3, 5}, {.3f, .65f, -.55f});
    viewer::InventoryDrag drag(inventory);
    require(inventory.assignShortcut(1, 0), "Could not open a spare shortcut");
    require(drag.pickUp(loadoutId("pistol")) && ground.drop(inventory, drag, weapons, {}, {0,0,-1}, clear), "Could not drop bound pistol");
    const auto bound = inventory.shortcutGround(loadoutId("pistol"));
    require(bound && bound != foreign && inventory.hotbar()[2] == loadoutId("pistol"), "A drop must preserve the binding to its specific ground body");
    viewer::Camera camera; camera.setPosition({3, 1.65f, 0});
    viewer::WeaponSwitch switching;
    require(!switching.begin(weapons, inventory, ground, camera, clear, 0, 10) && !inventory.owns(loadoutId("pistol")),
        "An out-of-reach shortcut must not acquire a distant weapon");
    camera.setPosition({1.8f, 1.65f, -.55f});
    require(!switching.begin(weapons, inventory, ground, camera, clear, 0, 10),
        "Ground shortcuts must use the tighter 1.5 metre horizontal interaction limit");
    camera.setPosition({0, 1.65f, 0});
    auto wall = viewer::BoxLayer::unitCube();
    wall.draws.push_back({0, glm::translate(glm::mat4(1), glm::vec3(0, 1, -.3f)) *
        glm::scale(glm::mat4(1), glm::vec3(2, 2, .1f)), "wall"});
    viewer::CollisionWorld blocked(wall);
    require(!switching.begin(weapons, inventory, ground, camera, blocked, 0, 10) && ground.count() == 2,
        "A shortcut must not retrieve through a wall");
    require(switching.begin(weapons, inventory, ground, camera, clear, 0, 10) && switching.pending() &&
        inventory.owns(loadoutId("pistol")) && ground.count() == 1 && ground.poses()[0].entry.id == foreign && weapons.slot() != 0,
        "Accepting a nearby shortcut must acquire that item once and start its timed draw");
    require(inventory.hotbar()[1].empty() && inventory.hotbar()[2] == loadoutId("pistol") &&
            inventory.placements().at(loadoutId("pistol")).storage == "body/hip_holster/holster",
        "Retrieval must reuse the existing shortcut and choose the empty holster");
    const auto ready = 10 + switching.timing()->total();
    require(!switching.update(weapons, inventory, ready - .001), "A ground shortcut bypassed the normal draw timer");
    camera.setPosition({100, 1.65f, 0});
    require(switching.update(weapons, inventory, ready) && weapons.slot() == 0 && weapons.state(0).loaded == 12,
        "A switch accepted in reach must complete after walking away, preserving the bound magazine");
}
void itemInstanceSequence() {
    const auto pistol = viewer::loadItem(std::filesystem::path(VIEWER_ITEM_ROOT)/"storage/weapons", "pistol");
    viewer::ItemInstances world, other;
    viewer::ItemId previous = 0;
    for (unsigned i = 1; i <= 105; ++i) {
        const auto item = world.create(pistol);
        require(item.id() == i && item.id() > previous && item.prototype() == "pistol" && world.lastSerial() == i,
            "Every new item must advance the world counter exactly once");
        require(item.id() == other.create(pistol).id(), "Independent worlds must have separate counters");
        previous = item.id();
    }
    world.resumeAfter(42);
    require(world.lastSerial() == 105, "Restoring an earlier checkpoint rewound the item counter");
    world.resumeAfter(std::numeric_limits<std::uint64_t>::max() - 1);
    require(world.create(pistol).id() > previous, "Restored serial did not advance");
    try { world.create(pistol); }
    catch (const std::overflow_error&) { return; }
    throw std::runtime_error("Item serial wrapped around");
}
void spareWeaponTransfers() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory = inventory_fixture::crowdedBackpack(root);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    viewer::CollisionWorld clear(viewer::Model{});
    const auto spare = inventory.find(loadoutId("pistol"))->withId(103);
    const auto id = ground.place(spare, 0, viewer::WeaponItem{0, 3, 42}, {0, .4f, -.7f});
    const auto original = inventory.placements().at(loadoutId("pistol"));
    const viewer::ItemPlacement pocket{"backpack/tactical_backpack/top_quick_access",0,0,0};
    require(!ground.take(id, inventory, weapons, original, {}) && ground.count() == 1 && inventory.hotbar()[7].empty() &&
            !inventory.owns(spare.id()) && !weapons.carriedWeapon(spare.id()) && weapons.equipped().loaded == 12,
            "Rejected placement changed ground ownership or the original magazine");
    require(ground.take(id, inventory, weapons, pocket, {}) && inventory.hotbar()[7] == spare.id() &&
            inventory.hotbar()[2] == loadoutId("pistol") && inventory.placements().at(spare.id()).storage == pocket.storage &&
            weapons.equipped().itemId == loadoutId("pistol") && weapons.equipped().loaded == 12,
            "A manual pickup must keep the chosen pocket and bind the spare without replacing the original pistol");
    const auto actions = viewer::actionShortcuts(inventory);
    viewer::ActionSelection selection;
    selection.cycle(1, actions, 0, spare.id());
    require(selection.selected() == 8, "Wheel navigation started from the wrong copy of a pistol");
    viewer::WeaponSwitch draw;
    require(!draw.begin(weapons, inventory, 1, 0, spare.id()) && !draw.pending() &&
            draw.begin(weapons, inventory, 0, 0, spare.id()) && draw.timing()->storageAccess > 0 &&
            draw.update(weapons, inventory, 10), "Changing copies must check weapon type and charge storage time");
    weapons.trigger(true);
    require(!weapons.fire(11) && weapons.equipped().loaded == 3, "Switching bypassed the spare's cooldown");
    weapons.trigger(false);
    viewer::WeaponReload reload;
    require(reload.begin(weapons, inventory, 12) && reload.update(weapons, inventory, 25) == 9 &&
            inventory.ammoCount("pistol_rounds") == 111 && weapons.equipped().loaded == 12,
            "Reloading a spare used the original pistol's magazine");
    weapons.trigger(true);
    require(weapons.fire(43), "Reloaded spare failed to fire after cooldown");
    const auto ready = weapons.equipped().readyAt;
    viewer::InventoryDrag drag(inventory);
    require(drag.pickUp(spare.id()) && ground.drop(inventory, drag, weapons, {}, {0,0,-1}, clear) &&
            weapons.equipped().itemId == loadoutId("pistol") && weapons.equipped().loaded == 12 && !weapons.carriedWeapon(spare.id()),
            "Dropping the selected spare lost the original pistol");
    const auto dropped = ground.poses().at(0).entry;
    require(dropped.item.id() == spare.id() && dropped.item.prototype() == "pistol" && dropped.weapon &&
            dropped.weapon->loaded == 11 && dropped.weapon->readyAt == ready &&
            inventory.shortcutGround(spare.id()) == dropped.id, "Drop lost the spare's identity, rounds or cooldown");
    viewer::Camera camera; camera.setPosition({0,1.65f,0});
    require(draw.begin(weapons, inventory, ground, camera, clear, 0, 44, spare.id()) && draw.update(weapons, inventory, 60) &&
            ground.count() == 0 && weapons.equipped().itemId == spare.id() && weapons.equipped().loaded == 11,
            "Ground shortcut resolved to the carried copy instead of retrieving the dropped spare");
    require(drag.pickUp(loadoutId("pistol")) && ground.drop(inventory, drag, weapons, {}, {0,0,-1}, clear) &&
            weapons.equipped().itemId == spare.id() && weapons.equipped().loaded == 11 &&
            ground.poses().at(0).entry.weapon.value().loaded == 12,
            "Dropping a stowed pistol changed the active copy");
}
void equipSecondMolotov() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory = viewer::loadPlayerInventory(root);
    viewer::Weapons weapons(root/"storage/weapons", root/"inventory.toml", true);
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    viewer::CollisionWorld clear(viewer::Model{});
    viewer::Camera camera;
    camera.setPosition({0, 1.65f, 0});
    camera.setOrientation(-90, 0);
    require(inventory.consumeGrenade(loadoutId("molotovs_2")) && weapons.discardItem(loadoutId("molotovs_2")), "Could not free space for a second Molotov");
    const auto incoming = inventory.find(loadoutId("molotov"))->withLiquidFill(.12f);
    const auto body = ground.add(incoming, 0, viewer::WeaponItem{5, 1, 4}, camera.position() + camera.direction());
    const auto incomingId = ground.rootBody(body)->item.id();
    require(incomingId != incoming.id(), "The second Molotov needs its own ID before pickup");
    require(ground.equip(weapons, inventory, camera, clear, {}), "Could not equip the second Molotov");
    const auto equipped = weapons.equipped().itemId;
    const auto* bottle = inventory.find(equipped);
    require(bottle && equipped == incomingId && bottle->liquidFillLitres() == .12f && weapons.equipped().readyAt == 4,
            "H must equip the newly acquired bottle with its own fill and cooldown");
    viewer::WeaponReload reload;
    weapons.trigger(true);
    require(weapons.fireAttempt(5, inventory, reload) == viewer::WeaponFireResult::fired &&
            !inventory.owns(equipped) && !weapons.carriedWeapon(equipped) && inventory.find(loadoutId("molotov"))->liquidFillLitres() == .75f,
            "Throwing the second Molotov must leave the original bottle full");
}
void individualGrenadeTransfers() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory = viewer::loadPlayerInventory(root);
    viewer::Weapons weapons(root/"storage/weapons", root/"inventory.toml", true);
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    viewer::CollisionWorld clear(viewer::Model{});
    viewer::Camera camera;
    camera.setPosition({0, 1.65f, 0});
    const auto id = loadoutId("he_grenade_5");
    const auto pocket = inventory.placements().at(id);
    const auto grenade = *inventory.find(id);
    viewer::WeaponSwitch draw;
    require(weapons.equip(4) && draw.begin(weapons, inventory, 4, 0, id) &&
            draw.update(weapons, inventory, 10) && weapons.equipped().itemId == id,
            "Switching between HE grenades must select the requested copy");
    require(ground.discard(weapons, inventory, camera, clear, {}) && !inventory.owns(id) &&
            !weapons.carriedWeapon(id) && weapons.state(4).reserve == 4 && ground.count() == 1,
            "Discarding one unprimed grenade must leave five carried");
    const auto dropped = ground.poses().front();
    require(dropped.entry.item.id() == id && dropped.entry.weapon && dropped.entry.weapon->loaded == 1 &&
            !dropped.entry.quantity && !weapons.storeWeapon(grenade, {4,0,0}) && !inventory.insert(grenade, 2, pocket),
            "An HE grenade cannot have an empty magazine or a stack count");
    require(ground.take(dropped.entry.id, inventory, weapons, pocket, dropped.body.center) && !ground.count() &&
            inventory.owns(id) && weapons.carriedWeapon(id) && weapons.state(4).reserve == 5,
            "Picking up a discarded grenade must restore the same physical item");
}
void pickupShortcuts() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    const auto catalog = viewer::loadPlayerInventory(root);
    viewer::InventoryContents contents;
    contents.skills = catalog.skills();
    contents.hotbar.fill(viewer::Shortcut::forSkill("punch"));
    for (int slot : {0, 3, 5, 6, 8, 9}) contents.hotbar[slot] = {};
    viewer::PlayerInventory inventory(catalog.storage(), contents);
    viewer::Weapons weapons(root/"storage/weapons", root/"inventory.toml", true);
    weapons.retainOnly(viewer::punchSlot);
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    viewer::CollisionWorld clear(viewer::Model{});
    viewer::Camera camera;
    camera.setPosition({0, 1.65f, 0});
    camera.setOrientation(-90, 0);
    const auto center = camera.position() + camera.direction();
    const auto take = [&](const viewer::Item& item, int x, std::optional<viewer::WeaponItem> weapon = {}) {
        const auto id = ground.place(item, 0, weapon, center);
        return ground.take(id, inventory, weapons, {"backpack/tactical_backpack/main", x, 0}, center);
    };
    const auto& tool = *catalog.find(loadoutId("hunting_knife"));
    require(take(tool, 0) && inventory.hotbar() == contents.hotbar, "An ungripped tool consumed a shortcut");
    ground.place(*catalog.find(loadoutId("pistol_rounds_1")), 1, {}, center);
    require(ground.pickUp(weapons, inventory, camera, clear) && inventory.hotbar() == contents.hotbar,
            "Reserve ammunition consumed a shortcut");

    ground.place(*catalog.find(loadoutId("pistol")), 0, viewer::WeaponItem{0, 4, 0}, center);
    require(ground.pickUp(weapons, inventory, camera, clear) && inventory.hotbar()[0] == loadoutId("pistol") &&
            weapons.slot() == viewer::punchSlot, "G must bind the first empty key without drawing the pistol");
    const auto knife = tool.withCrafting(tool.inventory().model, {{}}).withId(101);
    require(take(knife, 2) && inventory.hotbar()[3] == knife.id() &&
            viewer::actionShortcuts(inventory)[3].equipment == viewer::craftedSlot,
            "A gripped knife must take the next gap and resolve to its melee action");
    const auto can = viewer::loadItem(root/"storage/items", "spray_red").withId(102);
    ground.place(can, 0, {}, center);
    require(ground.equip(weapons, inventory, camera, clear, {}) && inventory.hotbar()[5] == can.id() &&
            viewer::actionShortcuts(inventory)[5].equipment == viewer::firstSpraySlot + can.sprayColor(),
            "H must bind the exact can to its color's spray action");
    require(take(*catalog.find(loadoutId("he_grenade")), 1, viewer::WeaponItem{4, 1, 0}) &&
            inventory.hotbar()[6] == loadoutId("he_grenade") && viewer::actionShortcuts(inventory)[6].equipment == 4,
            "An HE grenade must take the next free key and resolve to its throw action");
    const auto bindings = inventory.hotbar();
    require(take(*catalog.find(loadoutId("he_grenade_2")), 7, viewer::WeaponItem{4, 1, 0}) &&
            inventory.hotbar() == bindings && weapons.carriedWeapon(loadoutId("he_grenade_2")),
            "An additional grenade needs its own ID without using another automatic shortcut");
    ground.place(*catalog.find(loadoutId("molotov")), 0, viewer::WeaponItem{5, 1, 0}, center);
    require(ground.pickUp(weapons, inventory, camera, clear) && inventory.hotbar()[7] == viewer::Shortcut::forSkill("punch") &&
            inventory.hotbar()[8] == loadoutId("molotov") && viewer::actionShortcuts(inventory)[8].equipment == 5,
            "A Molotov must skip the occupied key and resolve to its own throw action");
    const auto withBottle = inventory.hotbar();
    ground.place(*catalog.find(loadoutId("molotovs_1")), 0, viewer::WeaponItem{5, 1, 0}, center);
    require(ground.pickUp(weapons, inventory, camera, clear) && inventory.hotbar() == withBottle &&
            weapons.carriedWeapon(loadoutId("molotovs_1")),
            "A second bottle must keep its own identity without taking another automatic shortcut");
    require(take(*catalog.find(loadoutId("stake")), 3, viewer::WeaponItem{viewer::stakeSlot, 0, 0}) &&
            inventory.hotbar()[9] == loadoutId("stake") && viewer::actionShortcuts(inventory)[9].equipment == viewer::stakeSlot,
            "A native melee weapon must take the last free key");
    const auto full = inventory.hotbar();
    const auto spare = catalog.find(loadoutId("pistol"))->withId(105);
    require(take(spare, 4, viewer::WeaponItem{0, 2, 0}) && inventory.hotbar() == full && inventory.owns(spare.id()),
            "A full hotbar must allow pickup without replacing an assignment");
}
void interruptedPistolDraw() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory = inventory_fixture::crowdedBackpack(root);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    viewer::CollisionWorld clear(viewer::Model{});
    const auto spare = inventory.find(loadoutId("pistol"))->withId(103);
    const viewer::ItemPlacement pocket{"backpack/tactical_backpack/top_quick_access",0,0,0};
    require(inventory.insert(spare, 0, pocket) && weapons.storeWeapon(spare, {0, 3, 42}), "Stowed spare fixture");
    viewer::InventoryDrag drag(inventory);
    viewer::WeaponSwitch draw;
    require(draw.begin(weapons, inventory, 0, 0, spare.id()) &&
            drag.pickUp(spare.id()) && ground.drop(inventory, drag, weapons, {}, {0,0,-1}, clear),
            "Could not drop the intended pistol during a draw");
    require(!draw.update(weapons, inventory, .01) && !draw.pending() && weapons.equipped().itemId == loadoutId("pistol"),
            "The original pistol kept a draw of the missing spare pending");
    const auto dropped = ground.poses().at(0);
    require(ground.take(dropped.entry.id, inventory, weapons, pocket, dropped.body.center) &&
            !draw.update(weapons, inventory, 10) && weapons.equipped().itemId == loadoutId("pistol"),
            "Recovering a dropped target revived a cancelled draw");
    require(draw.begin(weapons, inventory, 1, 11) && drag.pickUp(loadoutId("pistol")) &&
            ground.drop(inventory, drag, weapons, {}, {0,0,-1}, clear), "Could not replace the source pistol");
    require(!draw.update(weapons, inventory, 11.01) && !draw.pending() && !draw.update(weapons, inventory, 20) &&
            weapons.equipped().itemId == spare.id() && weapons.equipped().loaded == 3 && weapons.equipped().readyAt == 42,
            "A different source pistol in the same slot completed the interrupted draw");
}
void interruptedKnifeDraw() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory = inventory_fixture::crowdedBackpack(root);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    viewer::CollisionWorld clear(viewer::Model{});
    const auto model = viewer::loadItem(root/"storage/items", "hunting_knife");
    const auto knife = ground.instances().create(model.withCrafting(model.inventory().model, {{}}));
    require(inventory.insert(knife, 0, {"backpack/tactical_backpack/main",0,6,0}) &&
            inventory.assignShortcut(7, knife.id()), "Could not store the gripped knife");
    viewer::WeaponSwitch draw;
    require(draw.begin(weapons, inventory, viewer::craftedSlot, 0, knife.id()) && draw.pending(),
            "Stored knife shortcut did not start a draw");
    viewer::InventoryDrag drag(inventory);
    require(drag.pickUp(knife.id()) && ground.drop(inventory, drag, weapons, {}, {0,0,-1}, clear) &&
            !draw.update(weapons, inventory, 10) && !draw.pending() && !weapons.craftedItem() &&
            weapons.equipped().itemId == loadoutId("pistol") && ground.count() == 1,
            "Completing an interrupted draw recreated a knife that had left the inventory");
    viewer::Camera camera;
    camera.setPosition({0,1.65f,0});
    require(draw.begin(weapons, inventory, ground, camera, clear, viewer::craftedSlot, 11, knife.id()) &&
            ground.count() == 0 && inventory.owns(knife.id()) && draw.update(weapons, inventory, 25) &&
            weapons.craftedItem() && weapons.equipped().itemId == knife.id(),
            "The same knife shortcut could not retrieve and equip the dropped knife");
}
void stackMergeConservesMass() {
    const std::filesystem::path root(VIEWER_ITEM_ROOT);
    auto inventory=viewer::loadPlayerInventory(root);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    const auto item=*inventory.find(loadoutId("pistol_rounds_1"));
    const auto placement=inventory.placements().at(item.id());
    require(inventory.setQuantity(item.id(),0),"Could not empty the merge destination");
    const auto first=ground.add(item.withTag("first_pickup"),10,{}, {0,1,0});
    const auto second=ground.add(item.withTag("second_pickup"),50,{}, {.5f,1,0});
    const float before=ground.prop(first)->mass()+ground.prop(second)->mass();
    require(ground.take(first,inventory,weapons,placement,{0,1,0}) &&
            ground.take(second,inventory,weapons,placement,{0,1,0}) &&
            inventory.quantity(item.id())==60 && ground.count()==0,
        "Split ground stacks must merge without losing or duplicating their contents");
    require(inventory.find(item.id())->hasTag("first_pickup") && inventory.find(item.id())->hasTag("second_pickup"),
        "Merging a tagged pickup lost credit for one of the source stacks");
    viewer::InventoryDrag drag(inventory);
    viewer::CollisionWorld collision(viewer::Model{});
    require(drag.pickUp(item.id()) && ground.drop(inventory,drag,weapons,{0,0,0},{0,0,-1},collision),
        "Could not drop the merged stack");
    require(std::abs(ground.prop(ground.poses()[0].entry.id)->mass()-before)<1e-6f,
        "Picking up and dropping merged stacks must conserve their physical mass");
}
}
int main() {
    try {
        compoundQueries(); replicatedMassChanges(); thinColliderMasses(); stackPhysicsMasses(); stackMergeConservesMass(); boundGroundWeapons();
        itemInstanceSequence(); spareWeaponTransfers(); equipSecondMolotov(); individualGrenadeTransfers();
        pickupShortcuts(); interruptedPistolDraw(); interruptedKnifeDraw();
        const std::filesystem::path root(VIEWER_ITEM_ROOT);
        auto inventory = viewer::loadPlayerInventory(root);
        viewer::Weapons weapons(root / "storage/weapons", root / "inventory.toml", true);
        auto physics = std::make_shared<viewer::PhysicsWorld>();
        viewer::GroundItems ground(physics);
        auto model = viewer::BoxLayer::unitCube();
        model.draws.push_back({0, glm::scale(glm::mat4(1), glm::vec3(20,.1f,20)), "floor"});
        viewer::CollisionWorld collision(model);
        viewer::PhysicsScene scene(physics, collision, {-10,-1,-10}, {10,10,10});
        const auto placement = inventory.placements().at(loadoutId("pistol_rounds_1"));
        viewer::InventoryDrag drag(inventory);
        const auto bottle = loadoutId("molotovs_2");
        require(drag.pickUp(bottle) && inventory.consumeGrenade(bottle) && weapons.discardItem(bottle) &&
                !ground.drop(inventory, drag, weapons, {0,.05f,0}, {0,0,-1}, collision) &&
                drag.held() && !ground.count(), "An empty frame must never create a world item");
        drag.cancel();
        require(drag.pickUp(loadoutId("pistol_rounds_1")), "Could not pick up ammo fixture");
        require(ground.drop(inventory, drag, weapons, {0,.05f,0}, {0,0,-1}, collision), "Could not drop ammo");
        require(!inventory.owns(loadoutId("pistol_rounds_1")) && inventory.ammoCount("pistol_rounds") == 60 && ground.count() == 1,
            "Dropped ammo must leave ownership and usable reserves");
        const auto id = ground.nearby({0,.05f,0}).at(0).id;
        const auto spawnY = ground.poses()[0].body.center.y;
        for (int i = 0; i < 120; ++i) { ground.prepare(scene); physics->step(1.f/60); }
        const auto center = ground.poses()[0].body.center;
        require(center.y < spawnY - .3f && center.y > 0, "Dropped ammo must physically fall and settle on the floor");
        const auto body = ground.poses()[0].body;
        require(ground.nearby(center + body.rotation*glm::vec3(body.halfExtents.x + viewer::GroundItems::reach - .001f,0,0)).size() == 1 &&
                ground.nearby(center + body.rotation*glm::vec3(body.halfExtents.x + viewer::GroundItems::reach + .001f,0,0)).empty(),
                "Ground reach must use the two metre oriented collider boundary for the actual item model");
        require(!ground.take(id, inventory, weapons, placement, center + glm::vec3(3,0,0)), "Out-of-reach pickup succeeded");
        require(ground.take(id, inventory, weapons, placement, center), "Could not recover dropped ammo");
        require(inventory.quantity(loadoutId("pistol_rounds_1")) == 60 && inventory.ammoCount("pistol_rounds") == 120 && ground.count() == 0,
            "Pickup lost or duplicated ammo");
        require(!ground.take(id, inventory, weapons, placement, center), "A second pickup duplicated a removed item");
        const auto foreign = ground.add(*inventory.find(loadoutId("pistol_rounds_1")), 7, {}, {.5f,.5f,0});
        const auto foreignId = ground.rootBody(foreign)->item.id();
        auto freePlacement = placement; freePlacement.storage = "backpack/tactical_backpack/main"; freePlacement.x = 3; freePlacement.y = 8;
        require(ground.take(foreign, inventory, weapons, freePlacement, {0,0,0}), "A second player's stack must be transferable");
        require(inventory.ammoCount("pistol_rounds") == 127 && inventory.quantity(foreignId) == 7 &&
                inventory.find(foreignId)->prototype() == "pistol_rounds",
                "Transferred ammo must retain its identity, quantity and fingerprinted prototype");
        const auto pistolPlacement = inventory.placements().at(loadoutId("pistol"));
        const int loaded = weapons.state(0).loaded;
        require(drag.pickUp(loadoutId("pistol")) && ground.drop(inventory, drag, weapons, {0,.05f,0}, {1,0,0}, collision), "Could not drop pistol");
        require(!weapons.state(0).owned && !inventory.owns(loadoutId("pistol")), "Dropped weapon remained usable");
        require(ground.take(ground.nearby({0,0,0})[0].id, inventory, weapons, pistolPlacement, {0,0,0}), "Could not recover pistol");
        require(weapons.state(0).owned && weapons.state(0).loaded == loaded, "Weapon magazine changed on round trip");
        auto wall = viewer::BoxLayer::unitCube();
        wall.draws.push_back({0,glm::translate(glm::mat4(1),glm::vec3(0,.7f,-.4f)) * glm::scale(glm::mat4(1),glm::vec3(2,2,.1f)),"wall"});
        viewer::CollisionWorld blocked(wall);
        require(drag.pickUp(loadoutId("pistol_rounds_1")) && !ground.drop(inventory,drag,weapons,{0,.05f,0},{0,0,-1},blocked),
            "A drop through a wall must be rejected");
        require(inventory.owns(loadoutId("pistol_rounds_1")) && drag.held(), "Rejected drop lost the held item");
        drag.cancel();
        auto predictedInventory = inventory;
        auto predictedWeapons = weapons;
        viewer::InventoryDrag predictedDrag(predictedInventory);
        viewer::GroundItems predicted(std::make_shared<viewer::PhysicsWorld>(),true);
        require(predictedDrag.pickUp(loadoutId("pistol_rounds_1")) && predicted.drop(predictedInventory,predictedDrag,predictedWeapons,{0,.05f,0},{0,0,-1},collision),
            "Could not predict a client ground drop");
        const auto predictedId = predicted.nearby({0,0,0})[0].id;
        require(predicted.pending(predictedId) && !predicted.take(predictedId,predictedInventory,predictedWeapons,placement,{0,0,0}),
            "A predicted drop must wait for its authoritative ID before another pickup can address it");
        {
            auto quickInventory = viewer::loadPlayerInventory(root);
            viewer::Weapons quickWeapons(root / "storage/weapons", root / "inventory.toml", true);
            viewer::InventoryDrag clearBelt(quickInventory);
            const auto grenade = loadoutId("he_grenade_3");
            require(clearBelt.pickUp(grenade) && clearBelt.release() && quickWeapons.discardItem(grenade),
                    "Could not free the quick pickup belt cell");
            viewer::GroundItems quick(physics);
            viewer::Camera camera; camera.setPosition({0,1.65f,0}); camera.setOrientation(-90,0);
            viewer::CollisionWorld clear(viewer::Model{});
            const auto ammo = quick.add(*quickInventory.find(loadoutId("pistol_rounds_1")), 7, {}, {0,1.65f,-1});
            const auto stackId = quick.rootBody(ammo)->item.id();
            require(quick.pickUp(quickWeapons, quickInventory, camera, clear), "Quick pickup must acquire nearby ammo");
            require(quickInventory.ammoCount("pistol_rounds") == 127 && quickWeapons.slot() == 0,
                "Quick pickup must preserve quantity and the selected weapon");
            require(quickInventory.placements().at(stackId).storage.find("body/utility_belt/") == 0,
                "Quick pickup must choose a free belt cell over the slower backpack");
            const auto gun = quick.add(*quickInventory.find(loadoutId("pistol")), 0, viewer::WeaponItem{0,3,4}, {0,1.65f,-1});
            const auto gunId = quick.rootBody(gun)->item.id();
            require(quick.equip(quickWeapons, quickInventory, camera, clear, {}), "Equip pickup must swap an already-owned selected weapon type");
            require(quickWeapons.slot() == 0 && quickWeapons.state(0).loaded == 3 && quickWeapons.state(0).readyAt == 4 &&
                quickWeapons.equipped().itemId == gunId && quickInventory.placements().at(gunId).storage == "body/hip_holster/holster" && quick.count() == 1,
                "Equip swap must reuse the vacated holster and preserve the incoming magazine");
            const auto outgoing = quick.poses()[0].entry;
            require(outgoing.item.id() == loadoutId("pistol") && gunId != loadoutId("pistol") && outgoing.weapon && outgoing.weapon->slot == 0 && outgoing.weapon->loaded == 12,
                "Equip swap must leave the former weapon and its magazine on the ground");
            quick.erase(outgoing.id);
            quick.place(*quickInventory.find(loadoutId("submachine_gun")), 0, viewer::WeaponItem{1,7,0}, {0,1.65f,-1});
            require(!quick.equip(quickWeapons, quickInventory, camera, clear, {}) && quickWeapons.slot() == 0 &&
                quickWeapons.state(0).loaded == 3 && quick.count() == 1,
                "A rejected duplicate weapon must leave the selected weapon and ground ownership unchanged");
            auto wallModel = viewer::BoxLayer::unitCube();
            wallModel.draws.push_back({0,glm::translate(glm::mat4(1),glm::vec3(0,1.65f,-.5f)) *
                glm::scale(glm::mat4(1),glm::vec3(2,2,.1f)),"wall"});
            viewer::CollisionWorld wallCollision(wallModel);
            require(!quick.pickUp(quickWeapons, quickInventory, camera, wallCollision) &&
                !quick.equip(quickWeapons, quickInventory, camera, wallCollision, {}) && quick.count() == 1,
                "Quick pickup and equip must reject an occluded item");
        }
        {
            auto modeledInventory=viewer::loadPlayerInventory(root);
            viewer::Weapons modeledWeapons(root/"storage/weapons",root/"inventory.toml",true);
            auto modeledPhysics=std::make_shared<viewer::PhysicsWorld>();
            viewer::GroundItems modeled(modeledPhysics);
            for (const auto* name : {"duct_tape","wire_spool","nails","broom","reference_axe","arming_sword","cleaver","knife",
                                       "screwdriver","hammer","paring_knife","utility_knife","hunting_knife","machete"}) {
                const auto instance = loadoutId(name);
                const auto* item=modeledInventory.find(instance);
                require(item && !item->inventory().model.parts.empty(),"A modeled starter item is unavailable");
                const auto location=modeledInventory.placements().at(instance);
                const auto quantity=modeledInventory.quantity(instance);
                const float expectedMass=viewer::itemMassKg(*item,quantity);
                viewer::InventoryDrag modeledDrag(modeledInventory);
                require(modeledDrag.pickUp(instance) && modeled.drop(modeledInventory,modeledDrag,modeledWeapons,
                    {0,.05f,0},{0,0,-1},collision),"Could not physically drop a modeled crafting item");
                const auto pose=modeled.poses().at(0);
                const auto prop=modeled.prop(pose.entry.id);
                require(prop && prop->valid() && std::abs(prop->mass()-expectedMass)<1e-5f,
                    "A modeled ground item lost its authored physical mass");
                if (std::string(name)=="nails") {
                    require(std::abs(pose.body.halfExtents.y*2-.1f)<1e-6f && std::abs(pose.body.halfExtents.z-.0045f)<1e-6f,
                        "An ordinary nail must use its authored head/shaft colliders");
                    modeled.setNailPreviewSphere(*prop,true);
                    const auto preview=modeled.poses().at(0);
                    require(preview.body.halfExtents.x>.05f && preview.body.halfExtents==glm::vec3(preview.body.halfExtents.x) &&
                        modeled.prop(pose.entry.id)==prop,"Nail preview must enclose the whole nail without replacing its physical identity");
                    auto replicaPhysics=std::make_shared<viewer::PhysicsWorld>();
                    viewer::GroundItems replica(replicaPhysics,true);
                    replica.synchronize(modeled.poses());
                    require(replica.poses().at(0).body.halfExtents==preview.body.halfExtents,
                        "Replicas must reconstruct the nail's enclosing sphere from the authoritative envelope");
                    modeled.setNailPreviewSphere(*prop,false); replica.synchronize(modeled.poses());
                    require(replica.poses().at(0).body.halfExtents==pose.body.halfExtents && modeled.find(*prop),
                        "Replicas must restore primitive parts when the nail preview ends");
                }
                if (std::string(name)=="broom")
                    require(std::abs(pose.body.halfExtents.y*2-1.3f)<1e-6f,
                        "Broom collision does not match its rendered height");
                if (std::string(name)=="broom") {
                    const auto rayAt=[&](float x,float localY) {
                        return raycastPhysicsProp(modeledPhysics,pose.body.center+glm::vec3(x,localY,1),{0,0,-1},2);
                    };
                    require(!rayAt(.1f,.35f) && rayAt(0,.35f),"The broom handle must not inherit its broad brush width");
                }
                {
                    viewer::PhysicsGrab grip(*prop,{0,0,0},400);
                    require(grip.valid() && prop->grabbed(),"A modeled ground item cannot be physically gripped");
                    require(!modeled.take(pose.entry.id,modeledInventory,modeledWeapons,location,pose.body.center),
                        "A ground pickup must not steal a modeled item from an active hand");
                }
                if (std::string(name)=="arming_sword") {
                    viewer::Camera camera;
                    camera.setPosition(pose.body.center+glm::vec3(0,0,1));
                    camera.setOrientation(-90,0);
                    require(modeled.pickUp(modeledWeapons,modeledInventory,camera,collision) &&
                        modeledWeapons.slot()==viewer::craftedSlot && modeledInventory.owns(instance) &&
                        modeledInventory.placements().at(instance).storage==location.storage,
                        "Picking the sword back up must equip it and return it to the empty scabbard");
                } else {
                    require(modeled.take(pose.entry.id,modeledInventory,modeledWeapons,location,pose.body.center),
                        "A released modeled ground item cannot be picked up into inventory");
                }
                require(modeledInventory.quantity(instance)==quantity && modeled.count()==0,
                    "A modeled ground round-trip lost quantity or left a duplicate body");
            }
        }
        std::cout << "Ground item checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
