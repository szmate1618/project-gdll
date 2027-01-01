#include "furniture.hpp"
#include "ground_items.hpp"
#include "inventory/inventory_config.hpp"
#include "physics_grab.hpp"
#include "collision_world.hpp"
#include <box3d/box3d.h>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void step(const std::shared_ptr<viewer::PhysicsWorld>& world, int frames = 120) {
    for (int i = 0; i < frames; ++i) world->step(1.f/60);
}

void heldFixtures() {
    auto world = std::make_shared<viewer::PhysicsWorld>();
    const auto baseline = b3World_GetCounters(world->id());
    {
        viewer::GroundItems items(world);
        for (const auto kind : {viewer::FurnitureKind::WallClock,viewer::FurnitureKind::Radiator}) {
            const auto item = viewer::furnitureItem(kind).withTag("wall_mounted");
            const auto rotation = glm::angleAxis(glm::radians(37.f),glm::vec3(0,1,0));
            const auto id = items.add(item,0,{}, {0,1.8f,0},{},rotation);
            const auto before = items.prop(id)->center();
            items.prop(id)->applyImpulse({3,0,2},before);
            step(world);
            const auto pose = items.poses().back().body;
            require(glm::distance(pose.center,before)<.004f &&
                    std::abs(glm::dot(pose.rotation,rotation))>.999f,
                "Mounted fixtures must preserve their complete pose under gravity and an impulse");
            require(items.prop(id)->mass()>0,"Mounts must retain the furniture's dynamic physical mass");
            require(items.erase(id),"Mounted fixtures must support ordinary removal");
        }
    }
    const auto after = b3World_GetCounters(world->id());
    require(after.bodyCount==baseline.bodyCount && after.jointCount==baseline.jointCount,
        "Removing mounted fixtures must release both anchors and joints");
}

void grabbingReleasesMount() {
    auto world = std::make_shared<viewer::PhysicsWorld>();
    viewer::GroundItems items(world);
    const auto id = items.add(viewer::furnitureItem(viewer::FurnitureKind::WallClock).withTag("wall_mounted"),
        0,{}, {0,1.8f,0});
    const auto prop = *items.prop(id);
    {
        viewer::PhysicsGrab grab(prop,{},180);
        require(grab.valid() && !items.find(prop)->item.hasTag("wall_mounted"),
            "Grabbing a wall fixture must detach it and publish the unmounted state");
        require(b3World_GetCounters(world->id()).jointCount==1,
            "A hand grab must replace the mount instead of fighting its fixed joint");
    }
    step(world,60);
    require(items.prop(id)->center().y<0,"A detached fixture must resume ordinary falling physics");
}

void pickupAndDrop() {
    const auto catalog = viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
    viewer::InventoryContents empty; empty.definitions=catalog.definitions();
    viewer::PlayerInventory inventory(catalog.storage(),empty);
    viewer::Weapons weapons(std::filesystem::path(VIEWER_ITEM_ROOT)/"storage/weapons",
        std::filesystem::path(VIEWER_ITEM_ROOT)/"inventory.toml",true);
    auto world = std::make_shared<viewer::PhysicsWorld>();
    viewer::GroundItems items(world);
    const auto item = items.instances().create(viewer::furnitureItem(viewer::FurnitureKind::WallClock).withTag("wall_mounted"));
    const auto crafted = item.withCrafting(item.inventory().model, {{{0,0,0},{1,0,0,0}}});
    require(!crafted.hasTag("wall_mounted"),"Saved crafted definitions must not retain a wall attachment");
    const auto id = items.place(item,0,{}, {0,1.8f,0});
    const auto backpack = viewer::backpackStorageReference(catalog.storage().backpack->id);
    require(!items.take(id,inventory,weapons,{backpack,15,15,0},{0,1.8f,0}),
        "An invalid storage destination must reject the pickup");
    step(world,30);
    require(items.find(*items.prop(id))->item.hasTag("wall_mounted") && std::abs(items.prop(id)->center().y-1.8f)<.004f,
        "A rejected inventory transfer must leave the wall attachment intact");
    require(items.take(id,inventory,weapons,{backpack,0,0,0},{0,1.8f,0}) &&
            inventory.owns(item.id()) && !inventory.find(item.id())->hasTag("wall_mounted"),
        "Successful pickup must store a detached item");
    require(b3World_GetCounters(world->id()).bodyCount==0 && b3World_GetCounters(world->id()).jointCount==0,
        "Pickup must release all mounted world resources");
    viewer::InventoryDrag drag(inventory);
    viewer::CollisionWorld collision(viewer::Model{});
    require(drag.pickUp(item.id()) && items.drop(inventory,drag,weapons,{}, {0,0,-1},collision),
        "A collected wall clock must be droppable as an ordinary item");
    step(world,60);
    require(!items.poses()[0].entry.item.hasTag("wall_mounted") && items.poses()[0].body.center.y<0,
        "Dropped fixtures must not create a new wall anchor in midair");
}
}
int main() {
    try {
        heldFixtures(); grabbingReleasesMount(); pickupAndDrop();
        std::cout<<"Wall fixture attachment checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
