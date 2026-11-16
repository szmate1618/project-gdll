#include "interior_fixture.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "furniture.hpp"
#include "ground_items.hpp"
#include "item_model_geometry.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
using viewer::FurnitureKind;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Fixture {
    viewer::Model model = interior_fixture::town();
    std::shared_ptr<viewer::PhysicsWorld> physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors{viewer::prepareDoorPanels(model),physics};
    viewer::GroundItems items{physics};
    viewer::CollisionWorld collision{model,{},&doors};
    viewer::PhysicsScene scene{physics,collision,model.boundsMin,model.boundsMax};
    Fixture() { collision.setItemBoxes(&items.collisionBodies()); }
    std::uint64_t add(FurnitureKind kind, glm::vec3 floor) {
        const auto& item = viewer::furnitureItem(kind);
        const auto bounds = viewer::itemModelBounds(item.inventory().model);
        return items.add(item,0,{},floor+(bounds.minimum+bounds.maximum)*.5f);
    }
    void settle() {
        for (int frame = 0; frame < 240; ++frame) {
            items.prepare(scene,&doors);
            physics->step(1.f/60);
        }
    }
};

bool upright(const viewer::BoxPose& pose) {
    return glm::dot(pose.rotation*glm::vec3(0,1,0),glm::vec3(0,1,0)) > .98f;
}

void floorSupport() {
    Fixture fixture;
    constexpr std::array kinds{FurnitureKind::Wardrobe,FurnitureKind::Refrigerator,FurnitureKind::Cooker,
        FurnitureKind::WashingMachine,FurnitureKind::Toilet,FurnitureKind::ShelvingUnit,
        FurnitureKind::Mug,FurnitureKind::Plate,FurnitureKind::PottedPlant,
        FurnitureKind::FamilyPhotograph,FurnitureKind::Slipper};
    for (std::size_t i = 0; i < kinds.size(); ++i)
        fixture.add(kinds[i],{float(i%3)*4-4,.025f,float(i/3)*2.8f-4.2f});
    fixture.settle();
    require(fixture.items.count()==kinds.size(),"Settling must preserve every new household body");
    for (const auto& pose : fixture.items.poses()) {
        require(upright(pose.body),"A household item tipped over on a flat supporting floor");
        const float bottom = pose.body.center.y-pose.body.halfExtents.y;
        require(std::abs(bottom)<.035f,"A household item fell through or floated above the floor");
        require(std::isfinite(pose.body.center.x) && std::isfinite(pose.body.center.y) && std::isfinite(pose.body.center.z),
            "Household compound physics must remain finite");
    }
}

void shelfSupport() {
    Fixture fixture;
    const auto& shelf = viewer::furnitureItem(FurnitureKind::ShelvingUnit).inventory().model;
    const auto shelfBounds = viewer::itemModelBounds(shelf);
    const auto shelfCenter = (shelfBounds.minimum+shelfBounds.maximum)*.5f;
    const auto shelfId = fixture.add(FurnitureKind::ShelvingUnit,{0,.025f,0});
    struct Content { FurnitureKind kind; const char* board; std::uint64_t id = 0; };
    std::array contents{Content{FurnitureKind::Mug,"shelf_lower"},
        Content{FurnitureKind::Plate,"shelf_middle"},Content{FurnitureKind::FamilyPhotograph,"shelf_upper"},
        Content{FurnitureKind::PottedPlant,"shelf_top"}};
    const auto board = [&](const char* name) -> const viewer::ItemModelPart& {
        const auto found = std::find_if(shelf.parts.begin(),shelf.parts.end(),[&](const auto& part) { return part.name==name; });
        require(found!=shelf.parts.end(),"Freestanding shelf is missing a named support board");
        return *found;
    };
    std::set<std::uint64_t> ids{shelfId};
    for (auto& content : contents) {
        const auto& support = board(content.board);
        const auto top = support.center+support.rotation*glm::vec3(0,support.size.y*.5f,0);
        content.id = fixture.add(content.kind,top+glm::vec3(0,.05f,0));
        require(ids.insert(content.id).second,"Shelf contents need independently physical item identities");
    }
    fixture.settle();
    const auto poses = fixture.items.poses();
    const auto pose = [&](std::uint64_t id) -> const viewer::BoxPose& {
        const auto found = std::find_if(poses.begin(),poses.end(),[&](const auto& item) { return item.entry.id==id; });
        require(found!=poses.end(),"A physical shelf item disappeared while settling");
        return found->body;
    };
    const auto& shelfPose = pose(shelfId);
    require(upright(shelfPose) && std::abs(shelfPose.center.y-shelfPose.halfExtents.y)<.035f,
        "A freestanding shelf must remain upright on its own feet");
    const auto origin = shelfPose.center-shelfPose.rotation*shelfCenter;
    for (const auto& content : contents) {
        const auto& support = board(content.board);
        const auto top = origin+shelfPose.rotation*(support.center+support.rotation*glm::vec3(0,support.size.y*.5f,0));
        const auto& item = pose(content.id);
        require(upright(item),"Shelf contents must remain upright on their separate support boards");
        require(std::abs(item.center.y-item.halfExtents.y-top.y)<.04f,
            "A thin household item fell through or failed to settle on its shelf board");
        require(glm::length(glm::vec2(item.center.x-top.x,item.center.z-top.z))<.13f,
            "Shelf contents must remain on their intended boards rather than falling off an edge");
    }
    require(fixture.items.count()==5,"Shelving and its contents must remain five independently movable bodies");
}
}

int main() {
    try {
        floorSupport(); shelfSupport();
        std::cout << "Household floor and shelf physics checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
