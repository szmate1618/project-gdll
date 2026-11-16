#include "scene.hpp"
#include "server/world.hpp"
#include "client/snapshots.hpp"
#include "inventory_state.hpp"
#include "furniture.hpp"
#include "item_model_geometry.hpp"
#include "../../tests/shop_fixture.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
void configure(multiplayer::Scene& scene,const std::string& type,const glm::mat4& transform) {
    for (const auto& pose:scene.groundItems->poses()) scene.groundItems->erase(pose.entry.id);
    scene.floorplans.reset(); scene.collision.reset(); scene.doors.reset();
    scene.model=shop_fixture::shop(12,16,transform,type);
    scene.doors=std::make_unique<viewer::DoorLayer>(viewer::prepareDoorPanels(scene.model),scene.physics);
    scene.collision=std::make_unique<viewer::CollisionWorld>(scene.model,std::vector<viewer::TrunkCollider>{},scene.doors.get());
    scene.collision->setItemBoxes(&scene.groundItems->collisionBodies());
    scene.floorplans=std::make_unique<viewer::FloorplanLayer>(scene.model,*scene.doors,*scene.collision);
    const auto& door=scene.doors->panel(0);
    scene.spawnEye=door.center+door.outward*1.5f+glm::vec3(0,.65f,0);
}
void shop(multiplayer::Scene& server,multiplayer::Scene& client,const std::string& type,const glm::mat4& transform) {
    configure(server,type,transform); configure(client,type,transform);
    multiplayer::World world(server); const auto player=world.join();
    server.doors->setAngle(0,1.5f); world.step();
    require(server.floorplans->residentCount()==1 && client.floorplans->residentCount()==0,
        "Only the authority should load and furnish the shop before playback");
    const auto& authority=server.floorplans->resident().begin()->second;
    const auto expected=type=="convenience" ? viewer::HouseFloorplan::ShopKind::Convenience : viewer::HouseFloorplan::ShopKind::GeneralRetail;
    require(authority.shop==expected && authority.doors.size()==2,"Shop fixture must retain its profile and both service-room doors");
    require(server.groundItems->count()>5 && server.groundItems->count()<=80,"A server shop must receive its bounded native furnishings");
    const auto interior=authority.doors.back();
    const float angle=interior.panel.inward ? -1.1f : 1.1f;
    server.doors->setAngle(interior.id,angle);
    const auto bytes=multiplayer::encode(world.snapshot(player));
    const auto decoded=std::get<multiplayer::Snapshot>(multiplayer::decode(bytes.data(),bytes.size()));
    multiplayer::Snapshots playback;
    require(playback.push(decoded,1),"Shop snapshot must pass the normal codec and playback");
    playback.apply(client,1); client.floorplans->update({client.spawnEye}); playback.apply(client,1);
    multiplayer::applyGround(*client.groundItems,client.initialInventory,decoded.groundItems);
    require(client.floorplans->residentCount()==1,"A nearby client must independently generate its shop layout");
    const auto& replica=client.floorplans->resident().begin()->second;
    require(replica.shop==authority.shop && replica.rooms.size()==authority.rooms.size() && replica.doors.size()==authority.doors.size(),
        "Peers must agree on shop profile and topology");
    for (std::size_t i=0;i<authority.rooms.size();++i)
        require(authority.rooms[i].polygon==replica.rooms[i].polygon && authority.rooms[i].purpose==replica.rooms[i].purpose,
            "Shop room roles and polygons must be generated identically on both peers");
    require(std::abs(client.doors->angle(interior.id)-angle)<.001f,"Reserved shop doors must receive authoritative angles");
    const auto source=server.groundItems->poses(), copies=client.groundItems->poses();
    require(source.size()==copies.size(),"Shop replication must preserve every nearby item");
    bool checkout=false,registerFound=false,fridge=false;
    for (const auto& pose:source) {
        const auto found=std::find_if(copies.begin(),copies.end(),[&](const auto& copy) { return copy.entry.id==pose.entry.id; });
        require(found!=copies.end() && found->entry.item.id()==pose.entry.item.id() &&
                viewer::itemModelGeometryKey(found->entry.item.inventory().model)==viewer::itemModelGeometryKey(pose.entry.item.inventory().model) &&
                glm::distance(found->body.center,pose.body.center)<.01f &&
                std::abs(glm::dot(found->body.rotation,pose.body.rotation))>.9999f &&
                std::abs(client.groundItems->prop(found->entry.id)->mass()-server.groundItems->prop(pose.entry.id)->mass())<.001f,
            "Native shop models, masses, instance identities and poses must survive the snapshot codec");
        checkout|=pose.entry.item.prototype()==viewer::furnitureItem(viewer::FurnitureKind::CheckoutCounter).prototype();
        registerFound|=pose.entry.item.prototype()==viewer::furnitureItem(viewer::FurnitureKind::CashRegister).prototype();
        fridge|=pose.entry.item.prototype()==viewer::furnitureItem(viewer::FurnitureKind::ShopRefrigerator).prototype();
    }
    require(checkout && registerFound && fridge==(type=="convenience"),"Profiles must furnish a checkout and grocery-only cold display");
    client.floorplans->update({}); client.floorplans->update({client.spawnEye}); playback.apply(client,1);
    require(client.floorplans->resident().begin()->second.shop==expected && std::abs(client.doors->angle(interior.id)-angle)<.001f,
        "Shop profile and door IDs must survive independent client reentry");
    const auto id=source.back().entry.id;
    require(server.groundItems->erase(id),"Shop item must be removable for persistence verification");
    world.step();
    require(server.groundItems->count()+1==source.size(),"A later server update must not refill a collected shop item");
    world.leave(player); world.step();
}
}
int main(int argc,char** argv) {
    try {
        if (argc!=2) throw std::runtime_error("Test map required");
        multiplayer::Options options; options.map=argv[1]; options.zombieCount=0;
        options.trees=options.forests=options.cars=false;
        multiplayer::Scene server(options),client(options,{},std::nullopt,multiplayer::SceneRole::Replica);
        shop(server,client,"convenience",glm::mat4(1));
        const auto moved=glm::translate(glm::mat4(1),{87,5,-39})*glm::rotate(glm::mat4(1),glm::radians(31.f),glm::vec3(0,1,0))*
            glm::scale(glm::mat4(1),{-1,1,1});
        shop(server,client,"general",moved);
        std::cout<<"Shop layout, furnishing, native replication and reentry checks passed\n"; return 0;
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
