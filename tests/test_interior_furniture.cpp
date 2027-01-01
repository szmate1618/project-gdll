#include "interior_furniture.hpp"
#include "interior_wall_mount.hpp"
#include "interior_fixture.hpp"
#include "collision_box.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "furniture.hpp"
#include "ground_items.hpp"
#include "house_floorplan.hpp"
#include "house_polygon.hpp"
#include "item_model_geometry.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }

glm::vec2 point(const glm::mat4& node, glm::vec2 p) {
    const auto world = node*glm::vec4(p.x,0,p.y,1);
    return {world.x,world.z};
}

std::vector<glm::vec2> polygon(const glm::mat4& node, std::initializer_list<glm::vec2> points) {
    std::vector<glm::vec2> result;
    for (const auto p : points) result.push_back(point(node,p));
    return result;
}

viewer::HouseFloorplan plan(const glm::mat4& node = glm::mat4(1)) {
    viewer::HouseFloorplan result;
    result.name = "building_furniture_fixture";
    result.floor = node[3].y;
    result.ceiling = result.floor+3.5f;
    result.footprint = polygon(node,{{-7,-6},{7,-6},{7,6},{-7,6}});
    result.minimum = glm::vec3(1e6f); result.maximum = -result.minimum;
    for (const auto p : result.footprint) {
        result.minimum = glm::min(result.minimum,glm::vec3(p.x,result.floor,p.y));
        result.maximum = glm::max(result.maximum,glm::vec3(p.x,result.ceiling,p.y));
    }
    viewer::HouseRoom room;
    room.kind = viewer::HouseRoom::Kind::Living;
    room.polygon = result.footprint;
    result.rooms.push_back(std::move(room));
    return result;
}

struct Fixture {
    viewer::Model model;
    std::shared_ptr<viewer::PhysicsWorld> physics;
    viewer::DoorLayer doors;
    viewer::BoxLayer crates;
    viewer::GroundItems items;
    viewer::CollisionWorld collision;
    viewer::PhysicsScene scene;
    Fixture(bool courtyard = false, const glm::mat4& node = glm::mat4(1))
        : model(interior_fixture::town(courtyard,node)), physics(std::make_shared<viewer::PhysicsWorld>()),
          doors(viewer::prepareDoorPanels(model),physics), crates(physics), items(physics),
          collision(model,{},&doors), scene(physics,collision,model.boundsMin,model.boundsMax) {
        collision.setBoxes(&crates); collision.setItemBoxes(&items.collisionBodies());
    }
};

void validate(const Fixture& fixture, const viewer::HouseFloorplan& floorplan, const glm::mat4& node) {
    std::set<viewer::ItemId> ids;
    const auto inverse = glm::inverse(node);
    viewer::CollisionWorld staticWorld(fixture.model,{},&fixture.doors);
    for (const auto& pose : fixture.items.poses()) {
        require(ids.insert(pose.entry.item.id()).second,"Furniture instances must have distinct inventory identities");
        require(pose.entry.item.id() && !pose.entry.item.prototype().empty(),"Furniture must retain a native prototype under its instance identity");
        const viewer::CollisionBox box{pose.body.center,pose.body.halfExtents,pose.body.rotation};
        const float skin = pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::Rug).prototype() ? .001f : .01f;
        require(staticWorld.contacts(box,skin).empty(),"Furniture must clear rendered walls and doors when spawned");
        for (const auto corner : viewer::collisionBoxCorners(box)) {
            const auto local = glm::vec3(inverse*glm::vec4(corner,1));
            require(local.x > -7 && local.x < 7 && local.z > -6 && local.z < 6,
                "Furniture must fit inside the transformed building footprint");
            require(floorplan.contains({corner.x,corner.z}),"Furniture must avoid courtyards and exterior space");
        }
        for (std::size_t door = 0; door < fixture.doors.count(); ++door) {
            const auto& panel = fixture.doors.panel(door);
            for (int angle = -180; angle <= 180; angle += 15) {
                const auto rotation = glm::angleAxis(glm::radians(float(angle)),glm::vec3(0,1,0));
                const viewer::CollisionBox sweep{panel.hinge+rotation*(panel.center-panel.hinge),panel.halfExtents,rotation*panel.rotation};
                require(!viewer::collisionBoxContact(box,sweep,.10f),"Every door must retain its complete hinge sweep");
            }
        }
    }
}

void ordinaryHouse(const glm::mat4& node, std::uint32_t seed, bool settle) {
    Fixture fixture(false,node);
    auto floorplan = plan(node);
    const auto count = viewer::populateInteriorFurniture(floorplan,fixture.doors,fixture.collision,fixture.scene,fixture.items,seed);
    require(count == fixture.items.count() && count >= 25 && count <= 60,"Large residential rooms must fit a bounded complete household set");
    std::map<std::string,int> kinds;
    for (const auto& pose : fixture.items.poses()) ++kinds[pose.entry.item.prototype()];
    for (const auto kind : viewer::furnitureKinds) {
        const auto count = kinds[viewer::furnitureItem(kind).prototype()];
        const bool shop = kind==viewer::FurnitureKind::ShopShelf || kind==viewer::FurnitureKind::ShopGondola ||
            kind==viewer::FurnitureKind::CheckoutCounter || kind==viewer::FurnitureKind::CashRegister ||
            kind==viewer::FurnitureKind::ShopRefrigerator || kind==viewer::FurnitureKind::StockCarton ||
            kind==viewer::FurnitureKind::ProductPacket;
        const bool industrial = kind==viewer::FurnitureKind::Workbench || kind==viewer::FurnitureKind::ToolCabinet ||
            kind==viewer::FurnitureKind::Toolbox || kind==viewer::FurnitureKind::PalletRack ||
            kind==viewer::FurnitureKind::WoodenPallet || kind==viewer::FurnitureKind::PartsBin ||
            kind==viewer::FurnitureKind::ShippingCrate || kind==viewer::FurnitureKind::HandTruck;
        if (shop || industrial) require(count==0,"Commercial fixtures and stock must not appear in a household layout");
        else if (kind == viewer::FurnitureKind::Toilet || kind == viewer::FurnitureKind::WashingMachine || kind == viewer::FurnitureKind::Washbasin)
            require(count == 0,"Bathroom fixtures must not be exposed in an unlabeled living room or studio");
        else if (count < 1) throw std::runtime_error("Single-room home is missing household item: "+viewer::furnitureItem(kind).prototype());
    }
    require(kinds[viewer::furnitureItem(viewer::FurnitureKind::Chair).prototype()] == 2,"Dining tables need two separately movable chairs");
    require(kinds[viewer::furnitureItem(viewer::FurnitureKind::Slipper).prototype()] == 2,"Bedside slippers must be two independently movable objects");
    validate(fixture,floorplan,node);
    if (!settle) return;
    std::map<std::uint64_t,float> initialHeights;
    for (const auto& pose : fixture.items.poses()) initialHeights[pose.entry.id] = pose.body.center.y;
    for (int frame = 0; frame < 240; ++frame) { fixture.items.prepare(fixture.scene,&fixture.doors); fixture.physics->step(1.f/60); }
    for (const auto& pose : fixture.items.poses()) {
        const float bottom = pose.body.center.y-pose.body.halfExtents.y-node[3].y;
        if (pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::Pillow).prototype())
            require(bottom > .48f && bottom < .65f,"The separate pillow must settle on its bed mattress");
        else if (pose.entry.item.hasTag("wall_mounted"))
            require(bottom > .1f && std::abs(pose.body.center.y-initialHeights.at(pose.entry.id)) < .005f,
                "Mounted fixtures must retain their wall positions through shared physics");
        else if (pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::Mug).prototype() ||
                 pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::Plate).prototype() ||
                 pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::PottedPlant).prototype() ||
                 pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::FamilyPhotograph).prototype() ||
                 pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::TableLamp).prototype() ||
                 pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::Television).prototype() ||
                 pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::TeddyBear).prototype())
            require(bottom > .1f && std::abs(pose.body.center.y-initialHeights.at(pose.entry.id)) < .09f,
                "Small belongings must settle on their furniture surfaces instead of dropping to the floor");
        else require(std::abs(bottom) < .05f,"Furniture feet must remain supported by the actual floor");
    }
}

void roomAndStairClearance() {
    Fixture fixture;
    auto floorplan = plan();
    floorplan.rooms[0].polygon = {{-7,-6},{7,-6},{7,6},{2,6},{2,1},{-2,1},{-2,6},{-7,6}};
    viewer::HouseStaircase stair;
    stair.room = 0;
    stair.ramp = {{-1,-5},{1,-5},{1,-1},{-1,-1}};
    stair.opening = stair.ramp;
    stair.bottom = {0,0,-5}; stair.top = {0,3,-1};
    floorplan.stairs.push_back(stair);
    fixture.crates.add({-4,.5f,-3},{1,1,1});
    const auto count = viewer::populateInteriorFurniture(floorplan,fixture.doors,fixture.collision,fixture.scene,fixture.items,9);
    require(count >= 4,"A concave room with a reserved stair should still receive useful furniture");
    const viewer::CollisionBox stairSpace{{0,1.5f,-3},{1.35f,2,2.35f},{1,0,0,0}};
    const viewer::CollisionBox notch{{0,1.5f,3.5f},{2,2,2.5f},{1,0,0,0}};
    for (const auto& pose : fixture.items.poses()) {
        const viewer::CollisionBox box{pose.body.center,pose.body.halfExtents,pose.body.rotation};
        require(!viewer::collisionBoxContact(box,stairSpace),"Furniture must leave stair ramps and openings approachable");
        require(!viewer::collisionBoxContact(box,notch),"A concave room notch cannot be bridged by furniture edges");
        require(!viewer::collisionBoxContact(box,{{-4,.5f,-3},{.5f,.5f,.5f},{1,0,0,0}},.03f),
            "Furniture must avoid previously spawned crates");
    }
}

void courtyard() {
    Fixture fixture(true);
    auto floorplan = plan();
    floorplan.courtyards = {{{-1,-1},{1,-1},{1,1},{-1,1}}};
    require(viewer::populateInteriorFurniture(floorplan,fixture.doors,fixture.collision,fixture.scene,fixture.items,5) >= 5,
        "Courtyard homes must retain furniture in their supported wings");
    validate(fixture,floorplan,glm::mat4(1));
    const viewer::CollisionBox courtyardSpace{{0,1.5f,0},{1,2,1},{1,0,0,0}};
    for (const auto& pose : fixture.items.poses())
        require(!viewer::collisionBoxContact({pose.body.center,pose.body.halfExtents,pose.body.rotation},courtyardSpace),
            "A courtyard enclosed by a furniture footprint must also be rejected");
}

void eligibilityAndRoomRoles() {
    Fixture fixture;
    auto floorplan = plan();
    floorplan.kind = viewer::HouseFloorplan::Kind::IndustrialBuilding;
    floorplan.osmBuildingType = "industrial";
    require(!viewer::populateInteriorFurniture(floorplan,fixture.doors,fixture.collision,fixture.scene,fixture.items,1),
        "Industrial halls must not receive household furniture");
    floorplan.kind = viewer::HouseFloorplan::Kind::ComplexBuilding;
    floorplan.osmBuildingType = "residential";
    auto bedroom = floorplan.rooms[0];
    bedroom.kind = viewer::HouseRoom::Kind::SmallRoom;
    bedroom.polygon = {{-7,-6},{-.15f,-6},{-.15f,6},{-7,6}};
    floorplan.rooms[0].polygon = {{.15f,-6},{7,-6},{7,6},{.15f,6}};
    floorplan.rooms.push_back(bedroom);
    viewer::populateInteriorFurniture(floorplan,fixture.doors,fixture.collision,fixture.scene,fixture.items,2);
    bool foundBed = false, foundSofa = false;
    for (const auto& pose : fixture.items.poses()) {
        if (pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::Bed).prototype()) {
            foundBed = true; require(pose.body.center.x < 0,"Beds belong in the available small bedroom");
        }
        if (pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::Sofa).prototype()) {
            foundSofa = true; require(pose.body.center.x > 0,"Sofas belong in the living room");
        }
    }
    require(foundBed && foundSofa,"Explicit residential complex layouts should be furnished by room role");
}

void authoredBedroomAndBathroom() {
    Fixture fixture;
    auto floorplan = plan();
    auto bedroom = floorplan.rooms[0], bathroom = floorplan.rooms[0];
    bedroom.kind = bathroom.kind = viewer::HouseRoom::Kind::SmallRoom;
    bedroom.label = "Bedroom"; bedroom.polygon = {{-7,-6},{-.2f,-6},{-.2f,-.2f},{-7,-.2f}};
    bathroom.label = "Bathroom"; bathroom.polygon = {{-7,.2f},{-.2f,.2f},{-.2f,6},{-7,6}};
    floorplan.rooms[0].label = "Living room";
    floorplan.rooms[0].polygon = {{.2f,-6},{7,-6},{7,6},{.2f,6}};
    floorplan.rooms.push_back(bedroom); floorplan.rooms.push_back(bathroom);
    viewer::populateInteriorFurniture(floorplan,fixture.doors,fixture.collision,fixture.scene,fixture.items,3);
    std::set<std::string> found;
    for (const auto& pose : fixture.items.poses()) {
        const auto& type = pose.entry.item.prototype();
        found.insert(type);
        if (type == viewer::furnitureItem(viewer::FurnitureKind::Bed).prototype() ||
            type == viewer::furnitureItem(viewer::FurnitureKind::Wardrobe).prototype() ||
            type == viewer::furnitureItem(viewer::FurnitureKind::Slipper).prototype())
            require(pose.body.center.x < 0 && pose.body.center.z < 0,"Bedroom belongings must respect authored bedroom labels");
        if (type == viewer::furnitureItem(viewer::FurnitureKind::Toilet).prototype() ||
            type == viewer::furnitureItem(viewer::FurnitureKind::WashingMachine).prototype() ||
            type == viewer::furnitureItem(viewer::FurnitureKind::Washbasin).prototype())
            require(pose.body.center.x < 0 && pose.body.center.z > 0,"Bathroom fixtures must respect authored bathroom labels");
    }
    for (const auto kind : {viewer::FurnitureKind::Bed,viewer::FurnitureKind::Wardrobe,viewer::FurnitureKind::Slipper,
                           viewer::FurnitureKind::Toilet,viewer::FurnitureKind::WashingMachine,viewer::FurnitureKind::Washbasin,
                           viewer::FurnitureKind::TableLamp,viewer::FurnitureKind::TeddyBear,viewer::FurnitureKind::KitchenSink})
        require(found.count(viewer::furnitureItem(kind).prototype()),"Authored homes must receive their bedroom and bathroom furnishings");
}

void freestandingShelfSurfaces() {
    Fixture fixture;
    auto floorplan = plan();
    viewer::populateInteriorFurniture(floorplan,fixture.doors,fixture.collision,fixture.scene,fixture.items,0);
    const auto poses = fixture.items.poses();
    const auto shelf = std::find_if(poses.begin(),poses.end(),[](const auto& pose) {
        return pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::ShelvingUnit).prototype();
    });
    require(shelf != poses.end(),"A large living room must receive a freestanding shelf");
    const auto bounds = viewer::itemModelBounds(shelf->entry.item.inventory().model);
    const auto origin = shelf->body.center-shelf->body.rotation*((bounds.minimum+bounds.maximum)*.5f);
    require(std::abs(origin.y-floorplan.floor) < .05f,"Shelving must stand on the floor rather than attach to a wall");
    const auto gap = origin+shelf->body.rotation*glm::vec3(0,.45f,.05f);
    require(fixture.collision.contacts(viewer::CollisionBox{gap,{.04f,.05f,.04f},shelf->body.rotation}).empty(),
        "The interior of a freestanding shelf must remain physically open between boards");
    bool photograph = false, plant = false;
    const auto inverse = glm::conjugate(shelf->body.rotation);
    for (const auto& pose : poses) {
        const auto local = inverse*(pose.body.center-origin);
        const auto& type = pose.entry.item.prototype();
        if (type == viewer::furnitureItem(viewer::FurnitureKind::FamilyPhotograph).prototype()) {
            photograph = true;
            require(std::abs(local.x) < .45f && std::abs(local.z) < .2f && local.y > .7f && local.y < 1.2f,
                "The family photograph must be supported inside an open shelf compartment");
        }
        if (type == viewer::furnitureItem(viewer::FurnitureKind::PottedPlant).prototype()) {
            plant = true;
            require(std::abs(local.x) < .45f && std::abs(local.z) < .2f && local.y > 1.8f,
                "The potted plant must be supported by the shelf's top board");
        }
    }
    require(photograph && plant,"Freestanding shelving must carry separate household belongings");
}

void wallSupportAndMounting() {
    viewer::Model solid;
    solid.materials.push_back({});
    interior_fixture::quad(solid,{-2,0,0},{-2,3,0},{2,3,0},{2,0,0},"mount_wall");
    interior_fixture::bounds(solid);
    const viewer::CollisionBox clock{{0,1.8f,.075f},{.2f,.2f,.05f},{1,0,0,0}};
    viewer::CollisionWorld solidCollision(solid);
    require(viewer::furnitureWallSupport(solidCollision,clock),"A wall's two triangles must jointly support a fixture across their diagonal");

    viewer::Model window;
    window.materials.push_back({});
    for (const auto rectangle : std::array<glm::vec4,4>{{{-2,0,-.05f,3},{.05f,0,2,3},{-.05f,0,.05f,1.75f},{-.05f,1.85f,.05f,3}}})
        interior_fixture::quad(window,{rectangle.x,rectangle.y,0},{rectangle.x,rectangle.w,0},
            {rectangle.z,rectangle.w,0},{rectangle.z,rectangle.y,0},"mount_wall");
    interior_fixture::bounds(window);
    viewer::CollisionWorld windowCollision(window);
    require(!viewer::furnitureWallSupport(windowCollision,clock),"Supported fixture corners must not hide an enclosed window opening");

    Fixture fixture;
    auto floorplan = plan();
    viewer::populateInteriorFurniture(floorplan,fixture.doors,fixture.collision,fixture.scene,fixture.items,0);
    std::map<std::uint64_t,glm::vec3> mounts;
    for (const auto& pose : fixture.items.poses()) if (pose.entry.item.hasTag("wall_mounted")) {
        require(viewer::furnitureWallSupport(fixture.collision,{pose.body.center,pose.body.halfExtents,pose.body.rotation}),
            "A mounted household fixture must have real static support behind its complete back");
        mounts.emplace(pose.entry.id,pose.body.center);
    }
    require(mounts.size() == 2,"A large living room must fit one wall clock and one radiator");
    for (int frame=0;frame<180;++frame) { fixture.items.prepare(fixture.scene,&fixture.doors); fixture.physics->step(1.f/60); }
    for (const auto& pose : fixture.items.poses()) if (const auto found=mounts.find(pose.entry.id); found!=mounts.end())
        require(glm::distance(pose.body.center,found->second)<.005f,"Mounted clocks and radiators must survive gravity without dropping");

    auto open = interior_fixture::town();
    open.draws.erase(std::remove_if(open.draws.begin(),open.draws.end(),[](const auto& draw) {
        return draw.name != "terrain" && draw.name.find("_roof") == std::string::npos;
    }),open.draws.end());
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(open),physics);
    viewer::GroundItems items(physics);
    viewer::CollisionWorld collision(open,{},&doors);
    collision.setItemBoxes(&items.collisionBodies());
    viewer::PhysicsScene scene(physics,collision,open.boundsMin,open.boundsMax);
    viewer::populateInteriorFurniture(floorplan,doors,collision,scene,items,0);
    for (const auto& pose : items.poses())
        require(!pose.entry.item.hasTag("wall_mounted"),"Open room boundaries must not produce unsupported mounted objects");
}

void rugFloorClearance() {
    Fixture fixture;
    auto floorplan=plan();
    viewer::populateInteriorFurniture(floorplan,fixture.doors,fixture.collision,fixture.scene,fixture.items,0);
    const auto poses=fixture.items.poses();
    const auto rug=std::find_if(poses.begin(),poses.end(),[](const auto& pose) {
        return pose.entry.item.prototype()==viewer::furnitureItem(viewer::FurnitureKind::Rug).prototype();
    });
    require(rug!=poses.end(),"A large residential room must receive a floor rug");
    const auto& colliders=fixture.items.collisionBodies().colliders(rug->body.index);
    require(rug->entry.item.inventory().model.parts.size()>1 && colliders.size()==1 &&
            colliders.front().shape==viewer::PropColliderShape::Box && colliders.front().center==glm::vec3(0) &&
            colliders.front().halfExtents==rug->body.halfExtents &&
            colliders.front().materialId==viewer::propMaterialId("fiber"),
            "The woven pattern must share a single smooth, full-size fiber collider");
    const auto floor=fixture.collision.staticGroundAt(rug->body.center.x,rug->body.center.z,-.1f,.1f);
    require(floor && rug->body.center.y-rug->body.halfExtents.y-floor->height < .01f,
        "A rug must start directly on the static floor rather than on an object or elevated furniture surface");
    const viewer::CollisionBox bounds{rug->body.center,rug->body.halfExtents,rug->body.rotation};
    for (const auto& pose : poses) if (pose.entry.id!=rug->entry.id)
        for (const auto& part : fixture.items.collisionBodies().colliders(pose.body.index))
            require(!viewer::collisionBoxContact(bounds,{pose.body.center+pose.body.rotation*part.center,part.halfExtents,
                pose.body.rotation*part.rotation}),"A new rug must clear actual furniture components before the feet settle onto it");
}
}

int main() {
    try {
        ordinaryHouse(glm::mat4(1),0,true);
        const auto transformed = glm::translate(glm::mat4(1),{35,5,-27})*
            glm::rotate(glm::mat4(1),glm::radians(31.f),glm::vec3(0,1,0))*glm::scale(glm::mat4(1),{-1,1,1});
        ordinaryHouse(transformed,7,false);
        roomAndStairClearance(); courtyard(); eligibilityAndRoomRoles();
        authoredBedroomAndBathroom(); freestandingShelfSurfaces();
        wallSupportAndMounting(); rugFloorClearance();
        std::cout << "Interior furniture tests passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
