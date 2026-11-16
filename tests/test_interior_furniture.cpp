#include "interior_furniture.hpp"
#include "interior_fixture.hpp"
#include "collision_box.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "furniture.hpp"
#include "ground_items.hpp"
#include "house_floorplan.hpp"
#include "house_polygon.hpp"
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
    std::set<std::string> ids;
    const auto inverse = glm::inverse(node);
    viewer::CollisionWorld staticWorld(fixture.model,{},&fixture.doors);
    for (const auto& pose : fixture.items.poses()) {
        require(ids.insert(pose.entry.item.id()).second,"Furniture instances must have distinct inventory identities");
        require(pose.entry.item.id() != pose.entry.item.prototype(),"Furniture must retain a native prototype under its instance identity");
        const viewer::CollisionBox box{pose.body.center,pose.body.halfExtents,pose.body.rotation};
        require(staticWorld.contacts(box,.01f).empty(),"Furniture must clear rendered walls and doors when spawned");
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
    require(count == fixture.items.count() && count >= 7 && count <= 24,"Large residential rooms must fit a bounded complete furniture set");
    std::map<std::string,int> kinds;
    for (const auto& pose : fixture.items.poses()) ++kinds[pose.entry.item.prototype()];
    for (const auto kind : {viewer::FurnitureKind::Sofa,viewer::FurnitureKind::DiningTable,viewer::FurnitureKind::Chair,
         viewer::FurnitureKind::Bed,viewer::FurnitureKind::KitchenCupboard,viewer::FurnitureKind::Pillow})
        require(kinds[viewer::furnitureItem(kind).prototype()] >= 1,"Single-room homes should exercise all furniture types");
    require(kinds[viewer::furnitureItem(viewer::FurnitureKind::Chair).prototype()] == 2,"Dining tables need two separately movable chairs");
    validate(fixture,floorplan,node);
    if (!settle) return;
    for (int frame = 0; frame < 240; ++frame) { fixture.items.prepare(fixture.scene,&fixture.doors); fixture.physics->step(1.f/60); }
    for (const auto& pose : fixture.items.poses()) {
        const float bottom = pose.body.center.y-pose.body.halfExtents.y-node[3].y;
        if (pose.entry.item.prototype() == viewer::furnitureItem(viewer::FurnitureKind::Pillow).prototype())
            require(bottom > .48f && bottom < .65f,"The separate pillow must settle on its bed mattress");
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
}

int main() {
    try {
        ordinaryHouse(glm::mat4(1),0,true);
        const auto transformed = glm::translate(glm::mat4(1),{35,5,-27})*
            glm::rotate(glm::mat4(1),glm::radians(31.f),glm::vec3(0,1,0))*glm::scale(glm::mat4(1),{-1,1,1});
        ordinaryHouse(transformed,7,false);
        roomAndStairClearance(); courtyard(); eligibilityAndRoomRoles();
        std::cout << "Interior furniture tests passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
