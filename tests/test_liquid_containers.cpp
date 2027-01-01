#include "loadout_ids.hpp"
#include "weapon_reload.hpp"
#include "ground_items.hpp"
#include "collision_world.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/item_config.hpp"
#include "inventory/item_mass.hpp"
#include "item_model_geometry.hpp"
#include "liquid_geometry.hpp"
#include "physics_scene.hpp"
#include "hand_inventory.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
const std::filesystem::path root(VIEWER_ITEM_ROOT);
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
viewer::Model floorModel() {
    auto model=viewer::BoxLayer::unitCube();
    model.draws.push_back({0,glm::translate(glm::mat4(1),glm::vec3(0,-.05f,0))*
        glm::scale(glm::mat4(1),glm::vec3(20,.1f,20)),"floor"});
    return model;
}
b3BodyId bodyOf(const std::shared_ptr<viewer::PhysicsWorld>& world,const viewer::PhysicsProp& prop) {
    struct Query { const viewer::PhysicsProp& prop; std::shared_ptr<viewer::PhysicsWorld> world; b3BodyId body{}; } query{prop,world,{}};
    const auto center=prop.center();
    b3World_OverlapAABB(world->id(),{{center.x-1,center.y-1,center.z-1},{center.x+1,center.y+1,center.z+1}},
        b3DefaultQueryFilter(),[](b3ShapeId shape,void* context) {
            auto& current=*static_cast<Query*>(context);
            const auto body=b3Shape_GetBody(shape);
            if (viewer::PhysicsProp(current.world,body)==current.prop) { current.body=body; return false; }
            return true;
        },&query);
    require(b3Body_IsValid(query.body),"Could not resolve the liquid container body");
    return query.body;
}
std::vector<b3ShapeId> shapes(b3BodyId body) {
    std::vector<b3ShapeId> result(static_cast<std::size_t>(b3Body_GetShapeCount(body)));
    result.resize(static_cast<std::size_t>(b3Body_GetShapes(body,result.data(),static_cast<int>(result.size()))));
    return result;
}
glm::quat pouringRotation(const viewer::LiquidContainerConfig& config,float fill) {
    for (int angle=1;angle<180;++angle) {
        const auto rotation=glm::angleAxis(glm::radians(float(angle)),glm::vec3(0,0,-1));
        if (viewer::liquidGeometry(config,fill,rotation).openingWet) return rotation;
    }
    throw std::runtime_error("The can fixture has no pouring angle");
}
struct Fixture {
    std::shared_ptr<viewer::PhysicsWorld> world=std::make_shared<viewer::PhysicsWorld>(root/"storage");
    viewer::GroundItems ground{world};
    viewer::CollisionWorld collision{floorModel()};
    viewer::PhysicsScene scene{world,collision,{-10,-1,-10},{10,10,10}};
    void step() { ground.prepare(scene); world->step(viewer::PhysicsWorld::fixedStepSeconds); }
};
void physicalOpeningAndDryContainer() {
    Fixture fixture;
    const auto can=viewer::loadItem(root/"storage/items","gasoline_can");
    const auto& config=*can.inventory().liquidContainer;
    require(can.inventory().type=="liquid_container" && !can.inventory().stackable &&
        config.capacityLitres==20.5f && can.liquidFillLitres()==20,
        "The gasoline can must be a nonstackable 20.5 litre container with its current fill");
    const auto id=fixture.ground.add(can,0,{}, {0,1.5f,0});
    const auto prop=*fixture.ground.prop(id);
    const auto body=bodyOf(fixture.world,prop);
    // A floating, gravity-free body keeps its real mass available for assertions
    // without a grip or kinematic body's zero inverse mass masking changes.
    b3Body_SetGravityScale(body,0);
    require(std::abs(prop.mass()-16.f)<1e-4f,"The filled can must include its shell and 20 litres of gasoline");
    const auto bounds=viewer::itemModelBounds(can.inventory().model);
    const auto center=(bounds.minimum+bounds.maximum)*.5f;
    int sensors=0;
    for (const auto shape:shapes(body)) {
        if (!b3Shape_IsSensor(shape)) continue;
        ++sensors;
        const auto* hull=b3Shape_GetHull(shape);
        require(hull && hull->vertexCount==8,"The square opening must have a polygonal column sensor");
        const auto* points=b3GetHullPoints(hull);
        float low=100,high=-100;
        for (int index=0;index<hull->vertexCount;++index) {
            const glm::vec3 point{points[index].x+center.x,points[index].y+center.y,points[index].z+center.z};
            low=std::min(low,point.y); high=std::max(high,point.y);
            require(point.x>=.05f-1e-6f && point.x<=.1f+1e-6f && std::abs(point.z)<=.025f+1e-6f,
                "The opening sensor must follow the authored aperture footprint");
        }
        require(std::abs(low-(config.top-.005f))<1e-6f &&
            std::abs(high-(config.top+config.rimHeight))<1e-6f,
            "The opening sensor must extend 0.5 cm inward and through the raised rim");
    }
    require(sensors==1,"A liquid container must attach exactly one opening sensor");
    for (int index=0;index<12;++index) fixture.step();
    require(fixture.ground.liquidDrops().empty() && fixture.ground.find(prop)->item.liquidFillLitres()==20,
        "An upright can filled below its opening must not lose liquid");
    require(!fixture.ground.setLiquidFill(id,-.1f) && !fixture.ground.setLiquidFill(id,20.6f) &&
        fixture.ground.find(prop)->item.liquidFillLitres()==20,
        "Invalid fill updates must leave the physical container unchanged");
    require(fixture.ground.setLiquidFill(id,19),"Could not reduce the can's fill");
    for (const auto shape:shapes(body)) if (!b3Shape_IsSensor(shape)) {
        const auto filter=b3Shape_GetFilter(shape);
        require((filter.categoryBits&viewer::interiorBoxCategory) && (filter.maskBits&viewer::ordinaryBodyCategory),
            "Changing liquid mass must preserve the solid shell's collision and pickup filters");
    }
    b3Body_SetGravityScale(body,1);
    for (int index=0;index<180;++index) fixture.step();
    require(prop.center().y>.15f && prop.center().y<.3f,
        "A container must still land on the ground after a fill/mass change");
}
void pouringMassAndLanding() {
    Fixture fixture;
    const auto can=viewer::loadItem(root/"storage/items","gasoline_can");
    const auto rotation=pouringRotation(*can.inventory().liquidContainer,can.liquidFillLitres());
    const auto id=fixture.ground.add(can,0,{}, {0,1.5f,0},{},rotation);
    const auto prop=*fixture.ground.prop(id);
    const auto body=bodyOf(fixture.world,prop);
    b3Body_SetGravityScale(body,0);
    const float before=prop.mass();
    fixture.step();
    const auto drops=fixture.ground.liquidDrops();
    require(drops.size()==1 && std::abs(fixture.ground.find(prop)->item.liquidFillLitres()-19.95f)<1e-5f,
        "One wet physics step must pour one 0.5 dl parcel and subtract exactly that volume");
    require(std::abs(before-prop.mass()-.037f)<1e-4f,
        "Pouring 0.05 litres of gasoline must remove 0.037 kg from the container");
    const auto& drop=drops.front();
    require(std::abs(4.f/3*glm::pi<float>()*drop.radius*drop.radius*drop.radius*1000-.05f)<1e-6f,
        "The physical liquid sphere must contain the poured volume");
    struct Query { b3BodyId body{}; } query;
    b3World_OverlapAABB(fixture.world->id(),{{drop.center.x-.1f,drop.center.y-.1f,drop.center.z-.1f},
        {drop.center.x+.1f,drop.center.y+.1f,drop.center.z+.1f}},b3DefaultQueryFilter(),
        [](b3ShapeId shape,void* context) {
            if (b3Shape_GetType(shape)!=b3_sphereShape) return true;
            static_cast<Query*>(context)->body=b3Shape_GetBody(shape); return false;
        },&query);
    require(b3Body_IsValid(query.body) && std::abs(b3Body_GetMass(query.body)-.037f)<1e-5f,
        "Poured parcels must be actual spherical rigid bodies with their liquid mass");
    require(fixture.ground.setLiquidFill(id,0) && std::abs(prop.mass()-1.2f)<1e-5f,
        "An empty container must retain only its shell mass");
    for (int index=0;index<120;++index) fixture.step();
    const auto stains=fixture.ground.liquidStains();
    require(fixture.ground.liquidDrops().empty() && stains.size()==1,
        "The poured sphere must land on prepared scene geometry and leave one stain");
    require(stains[0].normal.y>.95f && std::abs(stains[0].point.y)<.03f &&
        stains[0].radius>drop.radius && std::abs(stains[0].opacity-.3f)<1e-5f,
        "A liquid landing must leave a translucent spreading stain on the ground surface");
    require(fixture.ground.find(prop)->item.liquidFillLitres()==0,
        "An empty tilted container must stop pouring");
    for (int index=0;index<1250;++index) fixture.step();
    require(fixture.ground.liquidStains().empty(),"Liquid ground stains must expire after their effect lifetime");
}
void capacityPreservesUnemittedLiquid() {
    const auto world=std::make_shared<viewer::PhysicsWorld>();
    viewer::GroundItems ground(world);
    const auto can=viewer::loadItem(root/"storage/items","gasoline_can");
    const auto id=ground.add(can,0,{}, {0,100,0});
    const auto prop=*ground.prop(id);
    b3Body_SetGravityScale(bodyOf(world,prop),0);
    for (std::size_t index=0;index<viewer::LiquidEffects::dropCapacity;++index) {
        require(ground.setLiquidFill(id,20.5f),"Could not refill the saturation fixture");
        world->step(viewer::PhysicsWorld::fixedStepSeconds);
    }
    require(ground.liquidDrops().size()==viewer::LiquidEffects::dropCapacity,
        "The saturation fixture must reach the bounded liquid parcel capacity");
    require(ground.setLiquidFill(id,20.5f),"Could not refill the saturated container");
    const float mass=prop.mass();
    world->step(viewer::PhysicsWorld::fixedStepSeconds);
    require(ground.find(prop)->item.liquidFillLitres()==20.5f && std::abs(prop.mass()-mass)<1e-5f &&
        ground.liquidDrops().size()==viewer::LiquidEffects::dropCapacity,
        "A rejected parcel emission must preserve the container's liquid volume and mass");
}
void storedFillRoundTrip() {
    auto storage=viewer::loadStorageLoadout(root/"storage");
    viewer::PlayerInventory inventory(storage,viewer::InventoryContents{});
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    const auto can=viewer::loadItem(root/"storage/items","gasoline_can").withLiquidFill(7.45f);
    const viewer::ItemPlacement placement{viewer::backpackStorageReference(storage.backpack->id),0,0,0};
    const auto id=ground.add(can,0,{}, {0,.5f,0});
    const auto first = ground.rootBody(id)->item.id();
    require(ground.take(id,inventory,weapons,placement,{0,0,0}) &&
        std::abs(inventory.find(first)->liquidFillLitres()-7.45f)<1e-5f,
        "Storing a partially filled container must retain its per-instance liquid volume");
    const auto secondId=ground.add(can.withLiquidFill(2.3f),0,{}, {.5f,.5f,0});
    const auto second = ground.rootBody(secondId)->item.id();
    auto secondPlacement=placement; secondPlacement.x=3;
    require(ground.take(secondId,inventory,weapons,secondPlacement,{0,0,0}) && inventory.items().size()==2,
        "Two containers of the same kind must be stored as separate nonstackable instances");
    require(std::abs(inventory.find(first)->liquidFillLitres()-7.45f)<1e-5f &&
        first != second && inventory.find(second) && std::abs(inventory.find(second)->liquidFillLitres()-2.3f)<1e-5f,
        "Acquiring a second container must preserve both independent fill volumes");
    viewer::InventoryDrag drag(inventory);
    viewer::CollisionWorld collision(viewer::Model{});
    require(drag.pickUp(first) && ground.drop(inventory,drag,weapons,{0,0,0},{0,0,-1},collision),
        "Could not drop the stored liquid container");
    const auto pose=ground.poses().front();
    require(std::abs(pose.entry.item.liquidFillLitres()-7.45f)<1e-5f &&
        std::abs(ground.prop(pose.entry.id)->mass()-(1.2f+7.45f*.74f))<1e-4f,
        "An inventory round trip must preserve the liquid volume and its physical mass");
}
void handReturnKeepsPouredFill() {
    const auto storage=viewer::loadStorageLoadout(root/"storage");
    viewer::PlayerInventory inventory(storage,viewer::InventoryContents{});
    const auto can=viewer::loadItem(root/"storage/items","gasoline_can").withId(1);
    const viewer::ItemPlacement placement{viewer::backpackStorageReference(storage.backpack->id),0,0,0};
    require(inventory.insert(can,0,placement),"Could not store the hand fixture can");
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    const auto world=std::make_shared<viewer::PhysicsWorld>();
    viewer::GroundItems ground(world);
    viewer::BoxLayer boxes(world);
    viewer::CollisionWorld collision(viewer::Model{});
    viewer::HandInventory hand(inventory);
    viewer::PlayerInteraction interaction;
    viewer::Camera camera; camera.setPosition({0,1.65f,0}); camera.setOrientation(-90,0);
    require(hand.begin(can.id()),"Could not begin retrieving the can");
    hand.update(100,camera,interaction,boxes,ground,weapons,collision);
    require(hand.active() && interaction.grabbing() && ground.count()==1,"Could not retrieve the physical can");
    const auto id=ground.poses().front().entry.id;
    require(ground.setLiquidFill(id,6.4f) && hand.store(interaction,ground,weapons),"Could not return the partially poured can");
    require(!hand.active() && ground.count()==0 && std::abs(inventory.find(can.id())->liquidFillLitres()-6.4f)<1e-5f,
        "Returning a physical hand preview must not restore its old liquid fill");
}
void drainedMolotovPickup() {
    Fixture fixture;
    auto inventory=viewer::loadPlayerInventory(root);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    const auto placement=inventory.placements().at(loadoutId("molotov"));
    viewer::InventoryDrag drag(inventory);
    require(weapons.equip(5) && drag.pickUp(loadoutId("molotov")) &&
            fixture.ground.drop(inventory,drag,weapons,{},{0,0,-1},fixture.collision),
        "Could not drop the loaded Molotov");
    const auto id=fixture.ground.poses().at(0).entry.id;
    const auto prop=*fixture.ground.prop(id);
    require(fixture.ground.setLiquidFill(id,viewer::LiquidEffects::pourLitres) &&
            fixture.ground.find(prop)->weapon->loaded==1,
        "A bottle with one parcel left must still be loaded");
    const auto& bottle=fixture.ground.find(prop)->item;
    const auto rotation=pouringRotation(*bottle.inventory().liquidContainer,bottle.liquidFillLitres());
    b3Body_SetTransform(bodyOf(fixture.world,prop),{0,1,0},{{rotation.x,rotation.y,rotation.z},rotation.w});
    fixture.step();
    const auto* drained=fixture.ground.find(prop);
    require(drained->item.liquidFillLitres()==0 && drained->weapon->loaded==0,
        "Pouring the last parcel must unload the ground bottle");
    require(fixture.ground.take(id,inventory,weapons,placement,{}) && weapons.equip(5,loadoutId("molotov")) &&
            inventory.find(loadoutId("molotov"))->liquidFillLitres()==0 && weapons.equipped().loaded==0,
        "Picking up and re-equipping an empty Molotov must keep it unloaded");
    bool launched=false;
    weapons.trigger(true);
    viewer::WeaponReload reload;
    require(weapons.fireAttempt(1,inventory,reload,[&](float, float) { launched=true; return true; })==viewer::WeaponFireResult::empty &&
            !launched && weapons.equipped().readyAt==0 && weapons.equipped().reserve==2,
        "A dry throw must not launch, start cooldown or spend a reserve");
}
void drainedMolotovHandReturn() {
    Fixture fixture;
    auto inventory=viewer::loadPlayerInventory(root);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    viewer::BoxLayer boxes(fixture.world);
    viewer::HandInventory hand(inventory);
    viewer::PlayerInteraction interaction;
    viewer::Camera camera;
    camera.setPosition({0,1.65f,0});
    require(weapons.equip(viewer::handlingSlot) && hand.begin(loadoutId("molotov")),"Could not retrieve the Molotov");
    hand.update(100,camera,interaction,boxes,fixture.ground,weapons,fixture.collision);
    require(interaction.grabbing() && fixture.ground.setLiquidFill(fixture.ground.poses().at(0).entry.id,0) &&
            hand.store(interaction,fixture.ground,weapons) && weapons.equip(5),
        "Could not return and equip a bottle drained in hand");
    weapons.trigger(true);
    require(inventory.find(loadoutId("molotov"))->liquidFillLitres()==0 && weapons.equipped().loaded==0 && !weapons.fire(1),
        "Returning a reserved bottle directly to storage must clear its carried round");
}
} // namespace

int main() {
    try {
        physicalOpeningAndDryContainer(); pouringMassAndLanding(); capacityPreservesUnemittedLiquid(); storedFillRoundTrip();
        handReturnKeepsPouredFill(); drainedMolotovPickup(); drainedMolotovHandReturn();
        std::cout<<"Liquid container runtime tests passed\n"; return 0;
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n'; return 1;
    }
}
