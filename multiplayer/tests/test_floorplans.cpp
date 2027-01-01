#include "scene.hpp"
#include "client/snapshots.hpp"
#include "server/world.hpp"
#include "zombie_replication_fixture.hpp"
#include "session_settings.hpp"
#include "inventory_state.hpp"
#include "campaign_checkpoint.hpp"
#include "starting_items.hpp"
#include "simulation_clock.hpp"
#include "house_navigation.hpp"
#include "player_fall_pose.hpp"
#include "physics_scene.hpp"
#include "physics_grab.hpp"
#include "window_layer.hpp"
#include "../../tests/window_fixture.hpp"
#include "../../tests/house_fixture.hpp"
#include "../../tests/apartment_fixture.hpp"
#include "../../tests/section_fixture.hpp"

#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void resetGeometry(multiplayer::Scene& scene) {
    scene.groundItems->clear();
    for (std::size_t i = 0; i < scene.boxes->count(); ++i) scene.boxes->retire(i);
    scene.floorplans.reset(); scene.collision.reset(); scene.doors.reset();
}
void house(multiplayer::Scene& scene, const std::string& name = "building_render_0", bool irregular = false) {
    resetGeometry(scene);
    scene.model = irregular ? house_fixture::outlined({{-5,-6},{-5,6},{2,6},{2,3},{5,3},{5,-6}}) : house_fixture::house();
    for (auto& draw : scene.model.draws) if (draw.name.rfind("building_house", 0) == 0)
        draw.name.replace(0, 14, name);
    scene.doors = std::make_unique<viewer::DoorLayer>(viewer::prepareDoorPanels(scene.model), scene.physics);
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model, std::vector<viewer::TrunkCollider>{}, scene.doors.get());
    scene.floorplans = std::make_unique<viewer::FloorplanLayer>(scene.model, *scene.doors, *scene.collision);
    scene.spawnEye = {0, 1.7f, 8};
}
void splitNailReturn(const multiplayer::Options& options) {
    multiplayer::Scene scene(options);
    house(scene);
    auto& ground=*scene.groundItems;
    auto& floors=*scene.floorplans;
    auto inventory=scene.initialInventory;
    auto weapons=scene.initialWeapons;
    ground.instances().issueLoadout(inventory,weapons);
    const auto ids=multiplayer::test::startingItems(scene.initialInventory,inventory);
    const auto source=ids.at("nails");
    // Free a faster cell. Ordinary pickup would start a second stack there.
    viewer::InventoryDrag drag(inventory);
    require(drag.pickUp(ids.at("bandages")) && drag.release(),"Could not free the top backpack cell");
    viewer::Camera camera;
    camera.setPosition({3,1.3f,-3});
    camera.setOrientation(-90,0);
    floors.loadRequired({camera.position()});
    viewer::PhysicsScene physics(scene.physics,*scene.collision,scene.model.boundsMin,scene.model.boundsMax);
    viewer::HandInventory hand(inventory);
    viewer::PlayerInteraction action;
    action.setCraftingMode(true,&ground);
    require(hand.begin(source,true),"Could not split a crafting nail");
    hand.update(0,camera,action,*scene.boxes,ground,weapons,*scene.collision);
    action.endCraftingDrag(camera);
    require(hand.finishCraftingPlacement(action,ground,weapons) && inventory.quantity(source)==19,
            "The loose nail must leave the original stack in storage");
    const auto nail=ground.poses().at(0).entry;
    action.setCraftingMode(false);
    require(action.grip(camera,*scene.boxes,*ground.prop(nail.id)),"Could not release the nail to physics");
    action.cancel();
    for (int tick=0;tick<600 && ground.count();++tick) {
        viewer::SimulationClock::instance().advance(multiplayer::tickSeconds);
        ground.prepare(physics,scene.doors.get());
        scene.physics->step(multiplayer::tickSeconds);
        viewer::InteriorObjects::stream(floors,ground,*scene.boxes,scene.initialInventory,{},{});
    }
    require(!ground.count() && ground.totalCount()==1,"Settled nail did not unload with the room");
    multiplayer::CampaignCheckpoint save;
    save.ground=multiplayer::captureAllGround(ground);
    save.operators["owner"].inventory=multiplayer::captureInventory(inventory,&weapons);
    const auto loaded=multiplayer::decodeCheckpoint(multiplayer::encodeCheckpoint(save));
    floors.loadRequired({camera.position()});
    viewer::InteriorObjects::activate(floors,ground,*scene.boxes,scene.initialInventory);
    require(ground.poses().at(0).entry.sourceStack==source,"Room streaming lost the original nail stack");

    ground.clear();
    ground.restore(scene.initialInventory,floors,loaded.ground);
    require(multiplayer::applyInventory(inventory,scene.initialInventory,loaded.operators.at("owner").inventory),
            "Could not reload the owner's nail stack");
    action.setCraftingMode(true,&ground);
    const auto prop=ground.prop(nail.id);
    require(prop && action.grip(camera,*scene.boxes,*prop) && hand.store(action,ground,weapons) &&
            !ground.count() && inventory.quantity(source)==20 && !inventory.owns(nail.item.id()),
            "Returning a reloaded nail must refill its original stack despite the faster empty cell");
}
void fallenOperator(multiplayer::Scene& scene) {
    house(scene);
    viewer::PhysicsScene physics(scene.physics,*scene.collision,scene.model.boundsMin,scene.model.boundsMax);
    auto& floors=*scene.floorplans;
    multiplayer::OperatorBodies bodies;
    multiplayer::OperatorBody saved;
    const glm::vec3 pelvis{3,4,-4};
    saved.parts=viewer::playerFallPose(pelvis,90,0,0,0).parts;
    saved.appearance=std::make_shared<const std::vector<std::uint8_t>>(1,42);
    bodies.restore(scene.physics,{saved},floors);
    require(!floors.residentCount() && bodies.nearby(pelvis).empty() && bodies.capture().front().parts==saved.parts,
            "Restoring a distant fallen operator must preserve the pose without a live rig");
    const auto appearance=bodies.capture().front().appearanceId;
    floors.loadRequired({pelvis});
    bodies.activate(scene.physics,floors);
    require(floors.residentCount()==1 && bodies.nearby(pelvis).size()==1,
            "Returning inside a closed building must load its floors and fallen operators");
    const auto release=[&](const auto& plan) { return bodies.release(plan); };
    floors.update({}, {}, release);
    require(floors.residentCount()==1,"A falling operator must keep the supporting floor");
    for (int i=0;i<600 && floors.residentCount();++i) {
        scene.physics->step(multiplayer::tickSeconds,[&](float) { bodies.prepare(physics); });
        floors.update({}, {}, release);
    }
    const auto cold=bodies.capture();
    require(!floors.residentCount() && bodies.nearby(pelvis).empty() && cold.size()==1 &&
            viewer::playerSkeleton(cold.front().parts).bones[0][3].y>3,"A settled operator must unload upstairs");
    floors.loadRequired({pelvis});
    bodies.activate(scene.physics,floors);
    const auto live=bodies.nearby(pelvis);
    require(live.size()==1 && live.front().appearanceId==appearance && live.front().appearance==saved.appearance &&
            viewer::playerSkeleton(live.front().parts).bones[0][3].y>3,"Reactivation changed a fallen operator's identity or floor");
}
void fallenZombie(const multiplayer::Options& options) {
    multiplayer::Scene scene(options);
    house(scene);
    auto& floors=*scene.floorplans;
    auto& zombies=scene.zombies;
    const glm::vec3 upstairs{3,3.2f,-4};
    floors.loadRequired({upstairs});
    auto& model=zombies.assets.emplace_back();
    model.skeleton.resize(1);
    model.frameCount=2; model.duration=1;
    model.boneFrames={glm::mat4(1),glm::mat4(1)};
    auto& actor=zombies.instances.emplace_back();
    actor.restRoot=actor.restTransform=actor.transform=glm::translate(glm::mat4(1),upstairs);
    zombies.rebuildSpatialIndex();
    multiplayer::World world(scene);
    require(zombies.knockDown(0,{},0),"Could not activate upstairs zombie");
    actor.bodyStains=7;
    world.step();
    require(floors.residentCount()==1 && actor.physicsRagdoll,"A falling zombie lost its supporting floor");
    for (int i=0;i<600 && !actor.ragdollSleeping;++i) world.step();
    require(actor.ragdollSleeping && !actor.removed,"Upstairs zombie did not settle");
    const auto root=actor.transform;
    const auto pose=actor.ragdollBones;
    multiplayer::Replication peer;
    multiplayer::Snapshot base; base.tick=1200;
    test_replication::readySnapshot(peer,scene,upstairs,base);
    const auto first=peer.nextPose(scene);
    require(first && first->sleeping,"Sleeping corpse was missing from nearby replication");
    peer.sent(*first); peer.acknowledge({first->id,first->version});
    world.step();
    require(!floors.residentCount() && actor.removed && actor.ragdoll && !actor.physicsRagdoll &&
            actor.ragdollBones.empty() && zombies.ragdollCount()==0,"Settled corpse kept the building loaded");
    base.tick+=60;
    require(peer.snapshot(scene,upstairs,base).zombies.empty() && !peer.nextPose(scene),
            "An unloaded corpse remained in multiplayer interest");
    scene.doors->setAngle(1,.6f);
    world.join();
    world.step();
    require(floors.residentCount()==1 && !actor.removed && actor.ragdoll && actor.physicsRagdoll &&
            actor.bodyStains==7 && zombies.ragdollCount()==1 && actor.ragdollBones==pose &&
            glm::distance(glm::vec3(actor.transform[3]),glm::vec3(root[3]))<.001f,
            "Reloading the house changed or resurrected its sleeping corpse");
    base.tick+=60;
    test_replication::readySnapshot(peer,scene,upstairs,base);
    const auto again=peer.nextPose(scene);
    require(again && again->id==first->id && again->version>first->version,
            "Returning peer missed the reactivated corpse pose");
}
void deferredContents(multiplayer::Scene& server, multiplayer::Scene& client) {
    for (auto* scene:{&server,&client}) {
        resetGeometry(*scene);
        scene->model=window_fixture::house();
        scene->doors=std::make_unique<viewer::DoorLayer>(viewer::prepareDoorPanels(scene->model),scene->physics);
        scene->collision=std::make_unique<viewer::CollisionWorld>(scene->model,std::vector<viewer::TrunkCollider>{},scene->doors.get());
        scene->collision->enableWindows(scene->model);
        scene->collision->setItemBoxes(&scene->groundItems->collisionBodies());
        scene->floorplans=std::make_unique<viewer::FloorplanLayer>(scene->model,*scene->doors,*scene->collision);
        scene->spawnEye={0,1.7f,17};
    }
    multiplayer::World world(server);
    const auto first=world.join(), second=world.join();
    server.collision->windows()->apply({4,0,0,120,105,true});
    world.step();
    require(server.floorplans->residentCount()==1 && server.groundItems->count()==0 &&
            world.snapshot(first).groundItems.empty(),"A distant broken pane should expose only the structure");
    const auto revision=server.floorplans->revision();
    auto& approaching=const_cast<multiplayer::ServerPlayer&>(world.players().at(second));
    approaching.controller.teleport({2,.01f,8});
    world.step();
    const auto count=server.groundItems->count();
    require(count>0 && server.floorplans->revision()==revision,
            "A second player approaching an existing floorplan should activate its contents");
    const auto bytes=multiplayer::encode(world.snapshot(first));
    const auto contents=std::get<multiplayer::Snapshot>(multiplayer::decode(bytes.data(),bytes.size()));
    multiplayer::applyGround(*client.groundItems,client.initialInventory,contents.groundItems);
    require(client.groundItems->count()==count && world.snapshot(second).groundItems.size()==count,
            "Both players must receive the same authoritative furnishings");
    // Drop an unrelated crate outside while the furniture is settling inside.
    viewer::BoxSpawnMotion motion;
    motion.velocity={0,-3,0};
    const auto outdoors=server.boxes->add({-2,.6f,11},glm::vec3(.25f),motion);
    for (int i=0;i<20;++i) world.step();
    require(server.groundItems->count()==count,"Two observers must not duplicate the contents");
    for (auto id:{first,second}) {
        const auto snapshot=world.snapshot(id);
        bool audible=false;
        for (const auto& event:snapshot.sounds) if (event.kind==multiplayer::SoundKind::impact) {
            require(event.position.z>6,"The server must suppress initial indoor settling sounds");
            if (glm::distance(event.position,glm::vec3(-2,0,11))<.5f) audible=true;
        }
        require(audible,"Real impacts must still reach both listeners during placement");
    }
    auto& items=*server.groundItems;
    const auto id=items.poses().front().entry.id;
    const auto original=*items.prop(id);
    world.leave(second);
    for (int i=0;i<120;++i) world.step();
    require(items.count()==count && server.floorplans->residentCount()==1,
            "The other observer still needs the house");
    items.reserve(id,true);
    world.leave(first);
    world.step();
    require(original.valid() && items.count()==count && server.floorplans->residentCount()==1,
            "A reserved prop must retain the room and its supports");
    items.reserve(id,false);
    {
        viewer::PhysicsGrab hand(original,{},300,true);
        hand.setTarget(original.center());
        for (int i=0;i<60;++i) world.step();
        require(hand.valid() && original.valid() && server.floorplans->residentCount()==1,
                "A crafting hold must keep the original body until the hand releases it");
    }
    const auto box=server.boxes->add({0,1.8f,4},glm::vec3(.2f));
    world.step();
    require(server.boxes->active(box) && server.floorplans->residentCount()==1,"A falling crate lost its supporting floor");
    for (int i=0;i<300 && server.floorplans->residentCount();++i) world.step();
    require(!original.valid() && !items.count() && items.totalCount()==count && !server.floorplans->residentCount() &&
            !server.boxes->active(box) && server.boxes->active(outdoors) && multiplayer::captureGround(items,{0,1,8}).empty(),
            "Settled indoor bodies must unload together while the outdoor crate stays live");
    const auto records=multiplayer::captureAllGround(items);
    require(records.size()==count,"Unloaded contents disappeared from the campaign view");
    const auto returning=world.join();
    world.step();
    require(items.count()==count && items.totalCount()==count && items.rootBody(id) &&
            server.boxes->active(box) && world.snapshot(returning).groundItems.size()==count,
            "Returning must recreate the original contents on their supporting floors exactly once");
    for (const auto& record:records)
        require(items.rootBody(record.id) && items.rootBody(record.id)->item.id()==record.item,"Furniture identity changed on return");
    world.leave(returning);
}
void irregular(multiplayer::Scene& server, multiplayer::Scene& client) {
    house(server, "building_irregular", true); house(client, "building_irregular", true);
    multiplayer::World world(server); const auto player = world.join();
    server.doors->setAngle(0, .7f); world.step();
    require(server.floorplans->residentCount() == 1, "Server must generate a near-orthogonal concave house");
    multiplayer::Snapshots playback;
    require(playback.push(world.snapshot(player), 1), "Irregular house snapshot must be accepted");
    playback.apply(client, 1); client.floorplans->update({client.spawnEye});
    const auto& a = server.floorplans->resident().begin()->second; const auto& b = client.floorplans->resident().begin()->second;
    require(a.footprint == b.footprint && a.footprint.size() == 6 && a.rooms.size() == b.rooms.size() && a.doors.size() == b.doors.size(),
            "Peers must independently produce the same concave outline, rooms and reserved door IDs");
    for (std::size_t i = 0; i < a.structure.primitives.size(); ++i) {
        const auto& first = a.structure.primitives[i]; const auto& second = b.structure.primitives[i];
        require(first.indices == second.indices && first.vertices.size() == second.vertices.size(), "Peers must generate identical irregular topology");
        for (std::size_t j = 0; j < first.vertices.size(); ++j)
            require(first.vertices[j].position == second.vertices[j].position, "Peers must generate identical clipped coordinates");
    }
    world.leave(player); world.step();
}
void prefab(multiplayer::Scene& server, multiplayer::Scene& client) {
    for (auto* scene : {&server, &client}) {
        resetGeometry(*scene);
        scene->model = apartment_fixture::block(24,20,11);
        scene->doors = std::make_unique<viewer::DoorLayer>(viewer::prepareDoorPanels(scene->model), scene->physics);
        scene->collision = std::make_unique<viewer::CollisionWorld>(scene->model, std::vector<viewer::TrunkCollider>{}, scene->doors.get());
        scene->floorplans = std::make_unique<viewer::FloorplanLayer>(scene->model, *scene->doors, *scene->collision);
        scene->spawnEye = {0,1.7f,12};
    }
    server.doors->setAngle(0, .7f);
    server.floorplans->update({server.spawnEye});
    const auto& initial = server.floorplans->resident().begin()->second;
    require(!initial.apartments.empty(), "Apartment blocks must expose stable flat ownership");
    const auto& firstFlat = initial.apartments.front();
    const auto& entry = server.doors->panel(firstFlat.entryDoor);
    auto flatApproach = entry.center + entry.outward * 1.2f;
    flatApproach.y = initial.floorHeight(firstFlat.storey) + .02f;
    client.spawnEye = flatApproach + glm::vec3(0,1.7f,0);
    multiplayer::World world(server);
    const auto player = world.join();
    // Ordinary joining deliberately finds an outdoor spawn. Place the test
    // observer on the landing to exercise the server's runtime activation.
    auto& residentPlayer = const_cast<multiplayer::ServerPlayer&>(world.players().at(player));
    residentPlayer.controller.teleport(flatApproach);
    server.doors->setAngle(0,.7f); world.step();
    require(server.floorplans->residentCount() == 1, "Server must stream a tall apartment block");
    const auto& authority = server.floorplans->resident().begin()->second;
    const auto upper = std::find_if(authority.doors.begin(), authority.doors.end(), [](const auto& d) { return d.storey == 10; });
    require(upper != authority.doors.end(), "Apartment fixture must reserve and install top-storey door IDs");
    server.doors->setAngle(upper->id,-.9f);
    multiplayer::Snapshots playback;
    const auto apartmentSnapshot = world.snapshot(player);
    require(playback.push(apartmentSnapshot,1), "Apartment snapshot must be accepted");
    multiplayer::applyGround(*client.groundItems,client.initialInventory,apartmentSnapshot.groundItems);
    playback.apply(client,1); client.floorplans->update({client.spawnEye}); playback.apply(client,1);
    const auto& replica = client.floorplans->resident().begin()->second;
    require(replica.kind == viewer::HouseFloorplan::Kind::PrefabApartmentBlock && replica.rooms.size() == authority.rooms.size() &&
            replica.doors.size() == authority.doors.size() && replica.stairs.size() == 10,
            "Peers must independently generate the same eleven-storey apartment topology");
    require(authority.apartments.size() == replica.apartments.size(),
            "Peers must independently agree on every flat identity");
    for (std::size_t i = 0; i < authority.apartments.size(); ++i) {
        const auto& a = authority.apartments[i]; const auto& b = replica.apartments[i];
        require(a.id == b.id && a.storey == b.storey && a.stack == b.stack &&
                a.rooms == b.rooms && a.entryDoor == b.entryDoor && a.polygon == b.polygon,
                "Flat owners and entrance IDs must match independently of client streaming");
    }
    for (std::size_t i = 0; i < authority.rooms.size(); ++i)
        require(authority.rooms[i].polygon == replica.rooms[i].polygon &&
                authority.rooms[i].purpose == replica.rooms[i].purpose &&
                authority.rooms[i].apartment == replica.rooms[i].apartment,
                "Apartment polygons, purposes and owners must match exactly between peers");
    require(server.groundItems->count() > 0,
            "Server observers must activate nearby flat furniture");
    if (client.groundItems->count() != server.groundItems->count())
        throw std::runtime_error("Flat furniture replica count: server="+std::to_string(server.groundItems->count())+
            " client="+std::to_string(client.groundItems->count())+" snapshot="+std::to_string(apartmentSnapshot.groundItems.size()));
    const auto copies = client.groundItems->poses();
    for (const auto& pose : server.groundItems->poses()) {
        const auto copy = std::find_if(copies.begin(), copies.end(), [&](const auto& p) { return p.entry.id == pose.entry.id; });
        require(copy != copies.end() && copy->entry.item.prototype() == pose.entry.item.prototype() &&
                glm::distance(copy->body.center, pose.body.center) < .02f,
                "Late-applied apartment furnishing must keep authoritative identities and poses");
    }
    require(std::abs(client.doors->angle(upper->id)+.9f) < .001f,
            "Replicated angles must reach reserved apartment doors above the family-house storey limit");
    const auto id = upper->id;
    client.floorplans->update({}); client.floorplans->update({client.spawnEye}); playback.apply(client,1);
    require(std::abs(client.doors->angle(id)+.9f) < .001f,
            "Apartment door IDs and movement must survive independent client eviction/reentry");
    world.leave(player); world.step();
}
void smallBuilding(multiplayer::Scene& server, multiplayer::Scene& client) {
    for (auto* scene : {&server, &client}) {
        resetGeometry(*scene);
        scene->model = house_fixture::outlined({{-2,-4},{-2,4},{2,4},{2,-4}});
        for (const auto& draw : scene->model.draws) if (draw.name == "building_house_windows")
            for (auto& vertex : scene->model.primitives[draw.primitive].vertices) vertex.position.x = -2;
        scene->doors = std::make_unique<viewer::DoorLayer>(viewer::prepareDoorPanels(scene->model), scene->physics);
        scene->collision = std::make_unique<viewer::CollisionWorld>(scene->model, std::vector<viewer::TrunkCollider>{}, scene->doors.get());
        scene->floorplans = std::make_unique<viewer::FloorplanLayer>(scene->model, *scene->doors, *scene->collision);
        scene->spawnEye = {0,1.7f,6};
    }
    multiplayer::World world(server);
    const auto player = world.join(); server.doors->setAngle(0,.7f); world.step();
    multiplayer::Snapshots playback;
    require(playback.push(world.snapshot(player),1), "Small-building snapshot must be accepted");
    playback.apply(client,1); client.floorplans->update({client.spawnEye});
    require(server.floorplans->residentCount() == 1 && client.floorplans->residentCount() == 1,
        "Server and client must independently stream the small building");
    const auto& a = server.floorplans->resident().begin()->second;
    const auto& b = client.floorplans->resident().begin()->second;
    require(a.kind == viewer::HouseFloorplan::Kind::SmallBuilding && b.kind == a.kind && a.rooms.size() == 2 &&
            a.doors.empty() && b.doors.empty() && a.stairs.size() == 1 && b.stairs.size() == 1 &&
            a.structure.primitives.size() == b.structure.primitives.size(),
        "Peers must generate open rooms and a connecting ramp without residential partitions");
    for (std::size_t i = 0; i < a.structure.primitives.size(); ++i) {
        const auto& first = a.structure.primitives[i]; const auto& second = b.structure.primitives[i];
        require(first.indices == second.indices && first.vertices.size() == second.vertices.size(),
            "Peers must generate identical small-building topology");
        for (std::size_t j = 0; j < first.vertices.size(); ++j)
            require(first.vertices[j].position == second.vertices[j].position,
                "Peers must generate identical small-building coordinates");
    }
    world.leave(player); world.step();
}
void lowRise(multiplayer::Scene& server, multiplayer::Scene& client) {
    for (const auto dimensions : {glm::vec2(12,40),glm::vec2(24,24),glm::vec2(40,45)}) {
        for (auto* scene : {&server,&client}) {
            resetGeometry(*scene);
            scene->model = apartment_fixture::block(dimensions.x,dimensions.y,3);
            scene->doors = std::make_unique<viewer::DoorLayer>(viewer::prepareDoorPanels(scene->model),scene->physics);
            scene->collision = std::make_unique<viewer::CollisionWorld>(scene->model,std::vector<viewer::TrunkCollider>{},scene->doors.get());
            scene->floorplans = std::make_unique<viewer::FloorplanLayer>(scene->model,*scene->doors,*scene->collision);
            scene->spawnEye = {0,1.7f,dimensions.y*.5f+2};
        }
        multiplayer::World world(server);
        const auto player = world.join(); server.doors->setAngle(0,.7f); world.step();
        require(server.floorplans->residentCount() == 1,"Server must stream the general low-rise category");
        const auto& a = server.floorplans->resident().begin()->second;
        const auto internal = a.doors.empty() ? std::optional<std::size_t>{} : a.doors.back().id;
        if (internal) server.doors->setAngle(*internal,-.8f);
        multiplayer::Snapshots playback;
        require(playback.push(world.snapshot(player),1),"Low-rise snapshot must be accepted");
        playback.apply(client,1); client.floorplans->update({client.spawnEye}); playback.apply(client,1);
        require(client.floorplans->residentCount() == 1,"Client must independently stream its low-rise layout");
        const auto& b = client.floorplans->resident().begin()->second;
        require(a.kind == viewer::HouseFloorplan::Kind::LowRiseBuilding && b.kind == a.kind &&
                a.rooms.size() == b.rooms.size() && a.doors.size() == b.doors.size() && a.stairs.size() == b.stairs.size() &&
                a.structure.primitives.size() == b.structure.primitives.size(),"Peers must generate identical low-rise topology");
        for (std::size_t i = 0; i < a.rooms.size(); ++i)
            require(a.rooms[i].polygon == b.rooms[i].polygon && a.rooms[i].kind == b.rooms[i].kind,
                "Low-rise room polygons and neutral labels must match between peers");
        for (std::size_t i = 0; i < a.structure.primitives.size(); ++i) {
            const auto& first = a.structure.primitives[i]; const auto& second = b.structure.primitives[i];
            require(first.indices == second.indices && first.vertices.size() == second.vertices.size(),
                "Low-rise triangulation must match between peers");
            for (std::size_t j = 0; j < first.vertices.size(); ++j)
                require(first.vertices[j].position == second.vertices[j].position,"Low-rise coordinates must match exactly between peers");
        }
        if (internal) require(std::abs(client.doors->angle(*internal)+.8f)<.001f,
            "Reserved low-rise internal doors must receive authoritative angles");
        client.floorplans->update({}); client.floorplans->update({client.spawnEye}); playback.apply(client,1);
        if (internal) require(std::abs(client.doors->angle(*internal)+.8f)<.001f,
            "Low-rise door IDs must survive independent eviction and reentry");
        world.leave(player); world.step();
    }
}
void complexBuildings(multiplayer::Scene& server,multiplayer::Scene& client) {
    for (int variant=0;variant<5;++variant) {
        for (auto* scene:{&server,&client}) {
            resetGeometry(*scene);
            scene->model=variant==0 ? section_fixture::lShape(2) : variant==1 ? section_fixture::courtyard(3) :
                variant==2 ? section_fixture::angled(2) : variant==3 ? section_fixture::lShape(2,glm::mat4(1),true) : section_fixture::mixedBasements();
            auto panels=viewer::prepareDoorPanels(scene->model);
            scene->spawnEye=panels[0].center+panels[0].outward*2.f+glm::vec3(0,.6f,0);
            scene->doors=std::make_unique<viewer::DoorLayer>(std::move(panels),scene->physics);
            scene->collision=std::make_unique<viewer::CollisionWorld>(scene->model,std::vector<viewer::TrunkCollider>{},scene->doors.get());
            scene->floorplans=std::make_unique<viewer::FloorplanLayer>(scene->model,*scene->doors,*scene->collision);
        }
        multiplayer::World world(server); const auto player=world.join(); server.doors->setAngle(0,1.5f); world.step();
        require(server.floorplans->residentCount()==1,"Server must activate complex wings through the exterior door");
        const auto& a=server.floorplans->resident().begin()->second;
        const auto internal=a.doors.empty() ? std::optional<std::size_t>{} : a.doors.back().id;
        const float angle=!a.doors.empty() && a.doors.back().panel.inward ? -.8f : .8f;
        if (internal) server.doors->setAngle(*internal,angle);
        multiplayer::Snapshots playback;
        require(playback.push(world.snapshot(player),1),"Complex-building snapshot must be accepted");
        playback.apply(client,1); client.floorplans->update({client.spawnEye}); playback.apply(client,1);
        require(client.floorplans->residentCount()==1,"Client must independently activate its complex layout");
        const auto& b=client.floorplans->resident().begin()->second;
        require(a.kind==viewer::HouseFloorplan::Kind::ComplexBuilding && b.kind==a.kind &&
                a.rooms.size()==b.rooms.size() && a.doors.size()==b.doors.size() && a.stairs.size()==b.stairs.size() &&
                a.passages.size()==b.passages.size() && a.volumes.size()==b.volumes.size() && a.courtyards==b.courtyards &&
                a.structure.primitives.size()==b.structure.primitives.size(),"Peers must generate identical connected section topology");
        for (std::size_t i=0;i<a.rooms.size();++i)
            require(a.rooms[i].polygon==b.rooms[i].polygon && a.rooms[i].floorElevation==b.rooms[i].floorElevation,
                "Peers must retain the same room boundaries and per-wing basement elevations");
        const auto* authority=server.floorplans->navigationGraph(a.name);
        const auto* replica=client.floorplans->navigationGraph(b.name);
        require(authority && replica && authority->nodes().size()==replica->nodes().size(),
            "Peers must prepare the same shared-space navigation nodes");
        for (std::size_t i=0;i<authority->nodes().size();++i) {
            require(authority->nodes()[i].point==replica->nodes()[i].point && authority->edges()[i].size()==replica->edges()[i].size(),
                "Shared-space navigation must be deterministic between peers");
            for (std::size_t j=0;j<authority->edges()[i].size();++j)
                require(authority->edges()[i][j].to==replica->edges()[i][j].to && authority->edges()[i][j].points==replica->edges()[i][j].points,
                    "Shared-space graph connections and paths must match between peers");
        }
        for (std::size_t i=0;i<a.passages.size();++i)
            require(a.passages[i].firstRoom==b.passages[i].firstRoom && a.passages[i].secondRoom==b.passages[i].secondRoom &&
                    a.passages[i].a==b.passages[i].a && a.passages[i].b==b.passages[i].b,"Section passage identities must match exactly between peers");
        for (std::size_t i=0;i<a.structure.primitives.size();++i) {
            const auto& first=a.structure.primitives[i]; const auto& second=b.structure.primitives[i];
            require(first.indices==second.indices && first.vertices.size()==second.vertices.size(),"Complex triangulation must match between peers");
            for (std::size_t j=0;j<first.vertices.size();++j)
                require(first.vertices[j].position==second.vertices[j].position,"Complex world coordinates must match exactly between peers");
        }
        client.floorplans->update({}); client.floorplans->update({client.spawnEye}); playback.apply(client,1);
        if (internal) require(std::abs(client.doors->angle(*internal)-angle)<.001f,"Section door IDs must retain authoritative state through reentry");
        world.leave(player); world.step();
    }
}
void utilityBuildings(multiplayer::Scene& server,multiplayer::Scene& client) {
    const std::vector<viewer::Model::BuildingUse> uses{{"industrial",""},{"garage",""},{"garages",""},
        {"commercial","",{{"shop","car_repair"}}},{"yes","",{{"shop","car_parts"}}},{"warehouse",""}};
    for (const auto& use:uses) {
        const auto& type=use.type;
        for (auto* scene:{&server,&client}) {
            resetGeometry(*scene);
            scene->model=section_fixture::lShape(2);
            scene->model.buildingUses["building_sections"]=use;
            auto panels=viewer::prepareDoorPanels(scene->model);
            scene->spawnEye=panels[0].center+panels[0].outward*2.f+glm::vec3(0,.6f,0);
            scene->doors=std::make_unique<viewer::DoorLayer>(std::move(panels),scene->physics);
            scene->collision=std::make_unique<viewer::CollisionWorld>(scene->model,std::vector<viewer::TrunkCollider>{},scene->doors.get());
            scene->floorplans=std::make_unique<viewer::FloorplanLayer>(scene->model,*scene->doors,*scene->collision);
        }
        multiplayer::World world(server); const auto player=world.join(); server.doors->setAngle(0,1.5f); world.step();
        multiplayer::Snapshots playback;
        require(playback.push(world.snapshot(player),1),"Typed-building snapshot must be accepted");
        playback.apply(client,1); client.floorplans->update({client.spawnEye});
        require(server.floorplans->residentCount()==1 && client.floorplans->residentCount()==1,"Both peers must stream typed wings");
        const auto& a=server.floorplans->resident().begin()->second; const auto& b=client.floorplans->resident().begin()->second;
        require(a.osmBuildingType==type && b.osmBuildingType==type && a.kind==b.kind && a.activity==b.activity &&
                a.activityEvidence==b.activityEvidence && !a.activityEvidence.empty() && a.upperFloors.empty() &&
                b.upperFloors.empty() && a.doors.empty() && b.doors.empty() && a.rooms.size()==b.rooms.size() &&
                a.industrial==b.industrial,
            "Peers must preserve source use and avoid window-derived utility storeys");
        for (std::size_t i=0;i<a.rooms.size();++i)
            require(a.rooms[i].purpose==b.rooms[i].purpose,"Typed room purposes must match between peers");
        for (std::size_t i=0;i<a.structure.primitives.size();++i) {
            const auto& first=a.structure.primitives[i]; const auto& second=b.structure.primitives[i];
            require(first.indices==second.indices && first.vertices.size()==second.vertices.size(),"Typed topology must match between peers");
            for (std::size_t j=0;j<first.vertices.size();++j)
                require(first.vertices[j].position==second.vertices[j].position,"Typed coordinates must match between peers");
        }
        world.leave(player); world.step();
    }
}
void encounters(multiplayer::Scene& server, multiplayer::Scene& client) {
    std::string name;
    for (int n = 0; n < 1000; ++n) {
        name = "building_encounter_" + std::to_string(n);
        if (viewer::hasInteriorZombieEncounter(name)) break;
    }
    house(server, name); house(client, name);
    constexpr std::size_t outdoor = 1, total = outdoor + viewer::interiorZombieReserve;
    for (auto* scene : {&server, &client}) {
        scene->zombies = viewer::ZombieLayer{};
        scene->zombies.assets.emplace_back(); scene->zombies.instances.resize(total);
        for (auto& actor : scene->zombies.instances) actor.removed = true;
    }
    server.zombies.rebuildSpatialIndex(); server.zombies.setPerceptionEnabled(false);
    server.interiorZombies = std::make_unique<viewer::InteriorZombies>(outdoor);
    const auto settings = multiplayer::sessionSettings(multiplayer::Options{}, server);
    const auto configured = multiplayer::applySessionSettings(multiplayer::Options{}, settings);
    require(settings.zombieCount == total && configured.replicaZombieCount == total,
            "Session discovery must advertise ordinary actors plus the shared reserve exactly once");
    multiplayer::World world(server);
    const auto player = world.join(); server.doors->setAngle(1, .7f); world.step();
    require(!server.zombies.instances[outdoor].removed, "Authoritative streaming must activate a reserved encounter actor");
    multiplayer::Snapshots playback;
    const auto deliver = [&](double seconds) {
        auto snapshot = world.snapshot(player);
        while (const auto setups = world.nextSetups(player)) {
            playback.pushSetups(client, *setups);
            world.setupsSent(player, *setups); world.acknowledgeSetups(player, test_replication::acknowledge(*setups));
        }
        test_replication::appendSamples(snapshot, world.snapshot(player));
        require(playback.push(snapshot, seconds), "Interior zombie movement snapshot must be accepted");
        playback.apply(client, seconds);
    };
    deliver(1);
    require(!client.zombies.instances[outdoor].removed && client.floorplans->residentCount() == 0 &&
            glm::distance(glm::vec3(client.zombies.instances[outdoor].restRoot[3]),
                          glm::vec3(server.zombies.instances[outdoor].restRoot[3])) < .02f,
            "A hidden client reserve must receive an actor without locally generating a floorplan");
    const auto root = server.zombies.instances[outdoor].restRoot;
    world.step();
    server.floorplans->update({});
    server.interiorZombies->update(*server.floorplans, server.zombies, *server.collision, {});
    require(server.zombies.instances[outdoor].removed, "Eviction must immediately remove sleepers from authoritative interest");
    deliver(2);
    playback.apply(client, 2 + multiplayer::zombieTimeoutSeconds);
    require(client.zombies.instances[outdoor].removed, "Sleeping interior actors must leave replicated interest");
    world.step(); deliver(8);
    require(!client.zombies.instances[outdoor].removed && server.zombies.instances[outdoor].restRoot == root &&
            client.zombies.instances.size() == total, "Reentry must reuse the same client/server actor slots");
}
void midnightEncounter(multiplayer::Scene& server) {
    std::vector<viewer::InteriorZombiePlacement> placements;
    std::vector<std::size_t> upstairs;
    for (int n = 0; n < 1000 && upstairs.empty(); ++n) {
        const auto name = "building_encounter_" + std::to_string(n);
        if (!viewer::hasInteriorZombieEncounter(name)) continue;
        house(server, name);
        server.doors->setAngle(1, .7f);
        server.floorplans->update({server.spawnEye});
        const auto& plan = server.floorplans->resident().begin()->second;
        placements = viewer::placeInteriorZombies(plan, *server.doors, *server.collision);
        for (std::size_t id = 0; id < placements.size(); ++id)
            if (plan.rooms.at(placements[id].room).storey > 0) upstairs.push_back(id);
    }
    require(!upstairs.empty(), "Midnight server fixture must place an upstairs encounter");
    server.zombies = viewer::ZombieLayer{};
    server.zombies.assets.emplace_back(); server.zombies.instances.resize(placements.size());
    for (auto& actor : server.zombies.instances) actor.removed = true;
    server.zombies.rebuildSpatialIndex();
    server.interiorZombies = std::make_unique<viewer::InteriorZombies>(0, placements.size());
    server.dayNight = {23, 1}; // Midnight lies between the second and third 60 Hz ticks.
    multiplayer::World world(server);
    world.join();
    world.step(); world.step();
    for (const auto id : upstairs)
        require(server.zombies.behaviors.find(id) && server.zombies.behaviors.find(id)->state == viewer::ZombieState::midnight,
                "Authoritative upstairs actors must remain inactive before the configured midnight");
    world.step();
    for (const auto id : upstairs)
        require(server.zombies.behaviors.find(id) && server.zombies.behaviors.find(id)->state != viewer::ZombieState::midnight,
                "Server behavior must wake upstairs actors on its negotiated day/night clock, without an exact midnight tick");
}
void playerHouseMembership(multiplayer::Scene& server) {
    house(server, "building_house_cache");
    server.interiorZombies.reset(); server.zombies = viewer::ZombieLayer{};
    server.spawnEye = {0, 1.7f, 0};
    multiplayer::World world(server);
    const auto inside = world.join();
    // Safe joining deliberately relocates indoor spawns outdoors. Put this
    // observer inside explicitly to exercise membership before doors open.
    auto& observer = const_cast<multiplayer::ServerPlayer&>(world.players().at(inside));
    observer.controller.teleport({0, .01f, 0});
    observer.camera.setPosition(observer.controller.eyePosition());
    world.step();
    require(world.players().at(inside).house.house() == std::optional<std::string>("building_house_cache"),
            "Authoritative players must expose cached building IDs even before an interior is generated");
    server.spawnEye = {0, 1.7f, 8};
    const auto outside = world.join(); world.step();
    require(world.players().at(outside).house.outside() && !world.players().at(outside).house.house(),
            "Authoritative outside players must expose an explicit empty house membership");
}
void playerScentEmission(multiplayer::Scene& server) {
    for (const bool inside : {false,true}) {
        house(server,"building_scent_cache");
        server.interiorZombies.reset(); server.zombies = viewer::ZombieLayer{};
        server.dogs = viewer::DogLayer{};
        // Keep a dog population to enable its session-owned scent field; no
        // living actor should attack or alter this emission-only fixture.
        server.dogs.instances.resize(1); server.dogs.instances[0].removed = true;
        multiplayer::World world(server); const auto id = world.join();
        auto& player = const_cast<multiplayer::ServerPlayer&>(world.players().at(id));
        if (inside) {
            player.controller.teleport({0,.01f,0});
            player.camera.setPosition(player.controller.eyePosition());
        }
        player.vitals.applyDamage(.01f, viewer::InjuryBodyPart::LeftShoulder);
        for (int tick = 0; tick < 65; ++tick) world.step();
        require(player.house.outside() != inside && player.vitals.bleeding(),
                "Scent fixture must retain its authoritative bleeding and house states");
        require(inside ? server.dogs.scent().activeCells() == 0 : server.dogs.scent().at(player.controller.feet()) > 0,
                "Only an authoritative bleeding outdoor player may emit scent");
        if (!inside) {
            const float before = server.dogs.scent().at(player.controller.feet());
            for (const auto& injury : player.vitals.healthState().injuries())
                player.vitals.healthState().bandage(injury.id());
            for (int tick = 0; tick < 60; ++tick) world.step();
            require(server.dogs.scent().at(player.controller.feet()) < before,
                    "Clearing the wound must stop deposits while old scent continues decaying");
        }
    }
}
} // namespace
int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Test map required");
        multiplayer::Options options; options.map = argv[1]; options.zombieCount = 0;
        options.trees = options.forests = options.cars = false;
        multiplayer::Scene server(options), client(options, {}, std::nullopt, multiplayer::SceneRole::Replica);
        fallenOperator(server);
        fallenZombie(options);
        deferredContents(server,client);
        house(server); house(client);
        multiplayer::World world(server);
        const auto player = world.join();
        server.doors->setAngle(1, .6f);
        world.step();
        require(server.floorplans->residentCount() == 1 && client.floorplans->residentCount() == 0,
                "Server must stream around authoritative players while the client remains independent");
        const auto& panel = server.floorplans->resident().begin()->second.doors.back();
        require(panel.storey == 1, "Replication fixture must exercise an upper-storey door");
        const auto door = panel.id;
        const float angle = panel.panel.inward ? -.8f : .8f;
        server.doors->setRestraint(door, {.05f, true});
        server.doors->setAngle(door, angle);
        const auto snapshot = world.snapshot(player);
        multiplayer::Snapshots playback;
        require(playback.push(snapshot, 1), "Server snapshot must be accepted");
        playback.apply(client, 1);
        require(!client.doors->present(door), "A distant replicated angle must not allocate interior geometry");
        require(client.doors->restraint(door).broken, "Broken restraint state must reach reserved nonresident doors");
        client.floorplans->update({{0, 1.7f, 8}});
        playback.apply(client, 1);
        require(client.floorplans->residentCount() == 1 && client.doors->present(door) && std::abs(client.doors->angle(door) - angle) < .001f,
                "Locally generated stable door IDs must receive the existing replicated door angle");
        const auto& a = server.floorplans->renderModel(); const auto& b = client.floorplans->renderModel();
        require(a.draws.size() == b.draws.size() && a.primitives.size() == b.primitives.size(), "Peers must generate identical topology");
        for (std::size_t i = 0; i < a.primitives.size(); ++i) {
            require(a.primitives[i].indices == b.primitives[i].indices && a.primitives[i].vertices.size() == b.primitives[i].vertices.size(), "Peers must generate identical triangles");
            for (std::size_t j = 0; j < a.primitives[i].vertices.size(); ++j)
                require(a.primitives[i].vertices[j].position == b.primitives[i].vertices[j].position, "Peers must independently generate identical coordinates");
        }
        client.floorplans->update({{0, 1.7f, 100}}); playback.apply(client, 1);
        require(!client.doors->present(door) && server.doors->present(door), "Client eviction must not change authoritative geometry");
        client.floorplans->update({{0, 1.7f, 8}}); playback.apply(client, 1);
        require(std::abs(client.doors->angle(door) - angle) < .001f, "Regenerated client panels must recover current authoritative movement");
        require(client.doors->restraint(door).broken, "Independent client eviction must retain the server's released restraint");
        world.leave(player); world.step();
        require(server.groundItems->count() > 0 && server.floorplans->residentCount() == 1,
                "Moving furniture must retain its supporting floors after players leave");
        for (const auto& pose : server.groundItems->poses()) server.groundItems->erase(pose.entry.id);
        world.step();
        require(server.floorplans->residentCount() == 0, "The server must evict when no player or furniture needs its floors");
        require(server.doors->restraint(door).broken, "Server eviction must not repair a broken restraint");
        irregular(server, client); prefab(server,client); smallBuilding(server,client); lowRise(server,client); complexBuildings(server,client); utilityBuildings(server,client); encounters(server, client);
        midnightEncounter(server);
        playerHouseMembership(server);
        playerScentEmission(server);
        splitNailReturn(options);
        std::cout << "Independent multiplayer floorplan and stable door playback tests passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
