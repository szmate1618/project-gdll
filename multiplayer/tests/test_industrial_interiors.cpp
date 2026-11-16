#include "scene.hpp"
#include "server/world.hpp"
#include "client/snapshots.hpp"
#include "inventory_state.hpp"
#include "furniture.hpp"
#include "item_model_geometry.hpp"
#include "../../tests/industrial_fixture.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
void configure(multiplayer::Scene& scene,const std::string& type,const glm::mat4& transform) {
    for (const auto& pose:scene.groundItems->poses()) scene.groundItems->erase(pose.entry.id);
    scene.floorplans.reset(); scene.collision.reset(); scene.doors.reset();
    const viewer::Model::BuildingUse use=type=="workshop" ?
        viewer::Model::BuildingUse{"yes","1",{{"shop","car_repair"}}} : viewer::Model::BuildingUse{type,"1",{}};
    scene.model=industrial_fixture::building(type=="garage" ? 8 : 16,type=="garage" ? 10 : 20,transform,use);
    scene.doors=std::make_unique<viewer::DoorLayer>(viewer::prepareDoorPanels(scene.model),scene.physics);
    scene.collision=std::make_unique<viewer::CollisionWorld>(scene.model,std::vector<viewer::TrunkCollider>{},scene.doors.get());
    scene.collision->setItemBoxes(&scene.groundItems->collisionBodies());
    scene.floorplans=std::make_unique<viewer::FloorplanLayer>(scene.model,*scene.doors,*scene.collision);
    const auto& door=scene.doors->panel(0);
    scene.spawnEye=door.center+door.outward*1.5f+glm::vec3(0,.65f,0);
}
void industrial(multiplayer::Scene& server,multiplayer::Scene& client,const std::string& type,const glm::mat4& transform) {
    configure(server,type,transform); configure(client,type,transform);
    multiplayer::World world(server); const auto player=world.join();
    server.doors->setAngle(0,1.5f); world.step();
    require(server.floorplans->residentCount()==1 && client.floorplans->residentCount()==0,
        "Only the authority should load and furnish the utility before playback");
    const auto& authority=server.floorplans->resident().begin()->second;
    using Kind=viewer::HouseFloorplan::IndustrialKind;
    const auto expected=type=="workshop" ? Kind::Workshop : type=="warehouse" ? Kind::Warehouse : Kind::Garage;
    require(authority.industrial==expected && (expected==Kind::Garage ? authority.doors.empty() : authority.doors.size()==2),
        "Utility fixture must retain its profile and only the safely fitted service-room doors");
    require(server.groundItems->count()>3 && server.groundItems->count()<=96,"A server utility must receive its bounded native furnishings");
    const auto doorId=authority.doors.empty() ? 0 : authority.doors.back().id;
    const auto& interior=server.doors->panel(doorId);
    const float angle=interior.inward ? -1.1f : 1.1f;
    server.doors->setAngle(doorId,angle);
    const auto bytes=multiplayer::encode(world.snapshot(player));
    const auto decoded=std::get<multiplayer::Snapshot>(multiplayer::decode(bytes.data(),bytes.size()));
    multiplayer::Snapshots playback;
    require(playback.push(decoded,1),"Utility snapshot must pass the normal codec and playback");
    playback.apply(client,1); client.floorplans->update({client.spawnEye}); playback.apply(client,1);
    multiplayer::applyGround(*client.groundItems,client.initialInventory,decoded.groundItems);
    require(client.floorplans->residentCount()==1,"A nearby client must independently generate its utility layout");
    const auto& replica=client.floorplans->resident().begin()->second;
    require(replica.industrial==authority.industrial && replica.rooms.size()==authority.rooms.size() && replica.doors.size()==authority.doors.size(),
        "Peers must agree on utility profile and topology");
    for (std::size_t i=0;i<authority.rooms.size();++i)
        require(authority.rooms[i].polygon==replica.rooms[i].polygon && authority.rooms[i].purpose==replica.rooms[i].purpose,
            "Utility room roles and polygons must be generated identically on both peers");
    require(std::abs(client.doors->angle(doorId)-angle)<.001f,"Reserved utility doors must receive authoritative angles");
    const auto source=server.groundItems->poses(), copies=client.groundItems->poses();
    require(source.size()==copies.size(),"Utility replication must preserve every nearby item");
    bool bench=false,rack=false,crate=false;
    for (const auto& pose:source) {
        const auto found=std::find_if(copies.begin(),copies.end(),[&](const auto& copy) { return copy.entry.id==pose.entry.id; });
        require(found!=copies.end() && found->entry.item.id()==pose.entry.item.id() &&
                viewer::itemModelGeometryKey(found->entry.item.inventory().model)==viewer::itemModelGeometryKey(pose.entry.item.inventory().model) &&
                glm::distance(found->body.center,pose.body.center)<.01f &&
                std::abs(glm::dot(found->body.rotation,pose.body.rotation))>.9999f &&
                std::abs(client.groundItems->prop(found->entry.id)->mass()-server.groundItems->prop(pose.entry.id)->mass())<.001f,
            "Native utility models, masses, instance identities and poses must survive the snapshot codec");
        bench|=pose.entry.item.prototype()==viewer::furnitureItem(viewer::FurnitureKind::Workbench).prototype();
        rack|=pose.entry.item.prototype()==viewer::furnitureItem(viewer::FurnitureKind::PalletRack).prototype();
        crate|=pose.entry.item.prototype()==viewer::furnitureItem(viewer::FurnitureKind::ShippingCrate).prototype();
        require(pose.entry.item.prototype()!=viewer::furnitureItem(viewer::FurnitureKind::Bed).prototype(),
            "Operational profiles must not receive household furnishing");
    }
    require(expected==Kind::Warehouse ? rack && crate : bench,
        "Utility profiles must receive operational furniture");
    client.floorplans->update({}); client.floorplans->update({client.spawnEye}); playback.apply(client,1);
    require(client.floorplans->resident().begin()->second.industrial==expected && std::abs(client.doors->angle(doorId)-angle)<.001f,
        "Utility profile and door IDs must survive independent client reentry");
    const auto id=source.back().entry.id;
    require(server.groundItems->erase(id),"Utility item must be removable for persistence verification");
    world.step();
    require(server.groundItems->count()+1==source.size(),"A later server update must not refill a collected utility item");
    world.leave(player); world.step();
}
}
int main(int argc,char** argv) {
    try {
        if (argc!=2) throw std::runtime_error("Test map required");
        multiplayer::Options options; options.map=argv[1]; options.zombieCount=0;
        options.trees=options.forests=options.cars=false;
        multiplayer::Scene server(options),client(options,{},std::nullopt,multiplayer::SceneRole::Replica);
        industrial(server,client,"garage",glm::mat4(1));
        industrial(server,client,"garages",glm::mat4(1));
        const auto moved=glm::translate(glm::mat4(1),{87,5,-39})*glm::rotate(glm::mat4(1),glm::radians(31.f),glm::vec3(0,1,0))*
            glm::scale(glm::mat4(1),{-1,1,1});
        industrial(server,client,"workshop",moved);
        industrial(server,client,"warehouse",moved);
        std::cout<<"Utility layout, furnishing, native replication and reentry checks passed\n"; return 0;
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
