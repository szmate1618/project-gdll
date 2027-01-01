#include "vehicle_access_fixture.hpp"
#include "zombie_replication_fixture.hpp"
#include "client/prediction.hpp"
#include "client/snapshots.hpp"
#include "vehicle_player.hpp"
#include "simulation_clock.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <iostream>
#include <fstream>
#include <json.hpp>
#include "file_fingerprint.hpp"
#include <stdexcept>

namespace {
using namespace multiplayer;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F run, const char* message) {
    bool rejected = false;
    try { run(); } catch (const std::exception&) { rejected = true; }
    require(rejected, message);
}
Options options(const char* asset) {
    Options result; result.map = asset; result.trees = result.forests = false; result.zombieCount = 0;
    return result;
}
void openGround(Scene& scene, float water = 0) {
    viewer::Model model; viewer::Primitive p;
    for (const glm::vec3 point : {glm::vec3(-120, 0, -120), {-120, 0, 120}, {120, 0, 120}, {120, 0, -120}}) {
        viewer::Vertex vertex; vertex.position = point; p.vertices.push_back(vertex);
    }
    p.indices = {0, 1, 2, 0, 2, 3}; model.primitives.push_back(p);
    viewer::DrawInstance draw; draw.name = "terrain"; model.draws.push_back(draw);
    if (water > 0) {
        for (auto& vertex : p.vertices) { vertex.position.y = water; vertex.position.x = std::max(5.f,vertex.position.x); }
        model.primitives.push_back(p);
        model.draws.push_back({1,glm::mat4(1),"water_surface_test"});
    }
    model.boundsMin = {-120, 0, -120}; model.boundsMax = {120, 8, 120};
    scene.model = std::move(model);
    scene.doors = std::make_unique<viewer::DoorLayer>(std::vector<viewer::DoorPanel>{}, scene.physics);
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model);
    scene.collision->setBoxes(scene.boxes.get()); scene.collision->setVehicles(scene.vehicles.get());
    scene.spawnEye = {-2.8f, 1.7f, -.25f};
}
Snapshot wire(const Snapshot& snapshot) {
    const auto bytes = encode(snapshot);
    return std::get<Snapshot>(decode(bytes.data(), bytes.size()));
}
void protocolChecks() {
    Snapshot s; s.vehicles.push_back({});
    s.vehicles[0].chassis.center = {2, .8f, -5};
    s.vehicles[0].wheels[0].rotation = glm::angleAxis(.7f, glm::vec3(1, 0, 0));
    for (unsigned flags = 0; flags < 8; ++flags) {
        auto& car = s.vehicles[0];
        car.brakeLights = (flags & 1) != 0;
        car.reverseLights = (flags & 2) != 0;
        car.stalled = (flags & 4) != 0;
        car.radioOn = flags == 2 || flags == 7;
        car.cabinFill = flags / 7.f;
        car.damage = static_cast<std::uint16_t>(0xe4b1u + flags);
        car.panels.broken=static_cast<std::uint16_t>(flags<<7);
        car.panels.travel[flags]=static_cast<std::uint8_t>(flags*31);
        const auto received = wire(s).vehicles.at(0);
        require(received.panels==car.panels,"Lost independent vehicle panels");
        require(received.radioOn == car.radioOn, "Vehicle radio did not survive the wire");
        require(received.stalled == car.stalled && received.cabinFill == car.cabinFill,
                "Vehicle water state did not survive the wire");
        require(received.damage == car.damage, "Vehicle panel damage did not survive the wire");
        require(received.brakeLights == car.brakeLights && received.reverseLights == car.reverseLights,
                "Vehicle lamp switches did not survive the wire");
    }
    s.vehicles[0].panels.broken=1024;
    rejects([&] { encode(s); },"Nonexistent pane accepted");
    s.vehicles[0].panels={};
    s.vehicles[0].cabinFill = 1.1f;
    rejects([&] { encode(s); }, "Impossible cabin fill accepted");
    s.vehicles[0].cabinFill = 0;
    PlayerState p; p.id = 1; p.vehicle = 0; p.seat = 0; s.players.push_back(p);
    const auto copy = wire(s);
    require(copy.players[0].vehicle == 0 && copy.vehicles[0].chassis.center == s.vehicles[0].chassis.center &&
            copy.vehicles[0].wheels[0].rotation == s.vehicles[0].wheels[0].rotation, "Vehicle wire pose lost rigid state");
    s.players.push_back(p); s.players.back().id = 2;
    rejects([&] { encode(s); }, "Two drivers occupied one car on the wire");
    s.players.back().seat = 1;
    require(wire(s).players[1].seat == 1, "Distinct passengers in one car must survive the wire");
    s.players.back().driving = true;
    rejects([&] { encode(s); }, "Passenger marked as driving");
    s.players.back().driving = false;
    s.players.back().vehicleClimb=viewer::VehicleClimb{{},1.5f,true};
    rejects([&] { encode(s); }, "Impossible climb progress accepted");
    s.players.back().vehicleClimb=viewer::VehicleClimb{{},.5f,false,viewer::VehicleRoute::sideWindow};
    rejects([&] { encode(s); }, "Window escape marked as entry");
    s.players.back().vehicleClimb->route=viewer::VehicleRoute::across;
    rejects([&] { encode(s); }, "Transfer to occupied seat accepted");
    s.players.back().vehicleClimb.reset();
    s.players.back().vehicleStrike=viewer::VehicleStrike{{},viewer::VehiclePart::FrontLeft,.5f};
    rejects([&] { encode(s); }, "Melee broke painted metal");
    s.players.back().vehicleStrike.reset();
    s.players.back().seat = 4;
    rejects([&] { encode(s); }, "A fifth seat was accepted");
    s.players.pop_back(); s.players[0].vehicle = 1;
    require(wire(s).players[0].vehicle == 1,
            "Occupancy must allow a car retained from earlier partial updates");
    s.players[0].vehicle = 0; s.vehicles[0].wheels[2].rotation = {0, 0, 0, 0};
    rejects([&] { encode(s); }, "Invalid wheel quaternion accepted");
    Command c; c.sequence = 1; c.contextAction = true;
    const auto bytes = encode(Commands{{c}});
    require(std::get<Commands>(decode(bytes.data(), bytes.size())).commands[0].contextAction, "Enter press lost on wire");
}
void parkedPopulation(const Options& o, const std::filesystem::path& directory) {
    std::filesystem::create_directories(directory);
    const auto map=directory/"map.glb", sidecar=directory/"abandoned_cars.instances.json";
    std::filesystem::copy_file(o.map,map,std::filesystem::copy_options::overwrite_existing);
    nlohmann::json document={{"schema","godollo.abandoned-car-placements"},{"version",1},
        {"map",{{"map_sha256",viewer::fileSha256(map)}}},
        {"transforms",{{"units","meters"},{"asset_axes",{{"forward","+Z"},{"up","+Y"},{"right","+X"}}}}},
        {"counts",{{"instances",1000}}},{"instances",nlohmann::json::array()}};
    for(int i=0;i<1000;++i) document["instances"].push_back({{"id",std::to_string(i)},
        {"position",{float(i%40)*6-100,.015f,float(i/40)*6-100}},{"rotation_xyzw",{0,0,0,1}}});
    {std::ofstream(sidecar)<<document;}
    auto selected=o; selected.map=map;
    Scene server(selected),client(selected);
    require(server.vehiclePlacements && server.vehiclePlacements->size()==1000 && server.vehicles->count()==0,
            "Scene did not load placement data without assigning client-side car types");
    require(client.fingerprint==server.fingerprint,"Identical placement publications changed session identity");
    // The tiny GLB has no terrain at these parking spots. Give the authority
    // a road while the replica must rely on the transmitted wheel poses.
    openGround(server);
    World world(server);
    require(server.vehicles->count()==1000,"Server did not instantiate every parked car");
    const auto parked = server.vehicles->pose(0);
    require(std::abs(parked.chassis.center.y - viewer::vehiclePivotHeight) < .0005f,
            "Server left a parked car above its road");
    Scene repeated(selected);
    openGround(repeated);
    World repeatedWorld(repeated);
    for (std::size_t i=0;i<1000;++i)
        require(repeated.vehicles->type(i)==server.vehicles->type(i),"Reloading the level changed parked car types");
    require(server.vehicles->simulatedCars().empty(),"Server activated suspension for the parked population");
    const auto observer=world.join();
    const auto state=wire(world.snapshot(observer));
    require(state.vehicles.size()==1000,"Full parked population was not replicated");
    // The complete initial population retries until a positive snapshot receipt.
    for (int tick = 0; tick < 3; ++tick) world.step();
    const auto baseline = wire(world.snapshot(observer));
    require(baseline.vehicles.size() == 1000, "Unreceived parked population was not retried");
    world.submit(observer, Commands{{}, baseline.tick});
    world.step();
    const auto quiet = wire(world.snapshot(observer));
    require(quiet.vehicles.empty(), "Acknowledged parked cars still filled ordinary snapshots");
    require(encode(quiet).size() < encode(state).size() / 10,
            "Stationary fleet traffic was not removed after acknowledgement");
    const auto lateObserver = world.join();
    const auto late = wire(world.snapshot(lateObserver));
    require(late.vehicles.size() == 1000, "Late join inherited the first peer's fleet receipts");
    auto disabled = selected; disabled.cars = false;
    Scene withoutCars(disabled);
    World emptyWorld(withoutCars);
    const auto emptyObserver = emptyWorld.join();
    require(withoutCars.vehicles->count() == 0 && emptyWorld.snapshot(emptyObserver).vehicles.empty(),
            "--no-cars did not suppress the parked population and its replication");
    require(withoutCars.fingerprint != server.fingerprint, "--no-cars matches a car-enabled session");
    disabled.map = o.map;
    Scene withoutFallback(disabled);
    World fallbackWorld(withoutFallback);
    require(withoutFallback.vehicles->count() == 0, "--no-cars spawned a fallback car without a sidecar");
    Snapshots playback;playback.push(state,0);playback.apply(client,0);
    playback.push(quiet, double(quiet.tick) / 60); playback.apply(client, double(quiet.tick) / 60);
    require(client.vehicles->count()==1000,"Late join lost parked cars");
    require(client.vehicles->simulatedCars().empty(),"Client allocated physics for replicated cars");
    for (const auto& wheel : client.vehicles->pose(0).wheels)
        require(std::abs(wheel[3].y - client.vehicles->config(0).tireRadius) < .0005f,
                "Client did not retain grounded wheel positions");
    std::set<std::size_t> types;
    for(std::size_t i=0;i<1000;++i) {
        types.insert(server.vehicles->type(i));
        require(client.vehicles->type(i)==server.vehicles->type(i),"Clients rerandomized vehicle types");
        require(glm::distance(client.vehicles->pose(i).chassis.center,server.vehicles->pose(i).chassis.center)<1e-5f,
                "Client lost a parked-car world pose");
    }
    require(types.size()>1,"Server assigned a fixed type to the parked population");
    document["instances"][0]["position"][0]=99;
    {std::ofstream(sidecar)<<document;}
    Scene changed(selected);
    require(changed.fingerprint!=server.fingerprint,"Parked car positions were not fingerprinted");
    // Exercise all independent population caps together. Increasing vehicle
    // capacity must still fit the existing bounded fragment/message budget.
    Snapshot full;
    full.vehicles.resize(maxVehicles);full.zombies.resize(maxZombieUpdatesPerSnapshot);full.boxes.resize(maxBoxes);
    full.doors.resize(maxDoors);full.players.resize(maxPlayers);
    for(std::size_t i=0;i<full.vehicles.size();++i) full.vehicles[i].id=static_cast<std::uint32_t>(i);
    for(std::size_t i=0;i<full.zombies.size();++i) full.zombies[i].id=static_cast<std::uint32_t>(i);
    for(std::size_t i=0;i<full.boxes.size();++i) full.boxes[i].id=static_cast<std::uint32_t>(i);
    for(std::size_t i=0;i<full.doors.size();++i) full.doors[i].id=static_cast<std::uint32_t>(i);
    for(std::size_t i=0;i<full.players.size();++i) full.players[i].id=static_cast<std::uint32_t>(i+1);
    require(encode(full).size()<=maxMessageBytes && wire(full).vehicles.size()==maxVehicles,
            "Maximum legal population no longer fits a complete snapshot");
}
void acknowledgedUpdates(const Options& o) {
    Scene server(o), client(o); openGround(server);
    server.vehicles->add({0, .8f, 0}); server.vehicles->add({12, .8f, 0});
    World world(server); const auto observer = world.join();
    for (int tick = 0; tick < 3; ++tick) world.step();
    Snapshots playback;
    const auto receive = [&](const Snapshot& state) {
        const auto copy = wire(state);
        const double now = double(copy.tick) / 60;
        require(playback.push(copy, now), "New car snapshot was rejected");
        playback.apply(client, now);
        world.submit(observer, Commands{{}, copy.tick});
    };
    receive(world.snapshot(observer));
    for (int tick = 0; tick < 3; ++tick) world.step();
    require(world.snapshot(observer).vehicles.empty(), "Initial fleet receipt was not forwarded");

    auto pose = server.vehicles->pose(1);
    pose.chassis.center.z = -3;
    for (auto& wheel : pose.wheels) wheel[3].z -= 3;
    server.vehicles->setPose(1, pose, {0, 0, -2});
    world.step();
    const auto moving = world.snapshot(observer);
    require(moving.vehicles.size() == 1 && moving.vehicles[0].id == 1,
            "Moving one car resent the parked fleet");
    receive(moving);

    pose.chassis.center.z = -6;
    for (auto& wheel : pose.wheels) wheel[3].z -= 3;
    server.vehicles->setPose(1, pose, {});
    world.step();
    const auto lostFinal = world.snapshot(observer); // Deliberately never delivered.
    require(lostFinal.vehicles.size() == 1 && lostFinal.vehicles[0].velocity == glm::vec3(0),
            "Stopping car did not publish a final pose");
    world.submit(observer, Commands{{}, moving.tick});
    world.step();
    const auto retry = world.snapshot(observer);
    require(retry.vehicles.size() == 1 && retry.vehicles[0].chassis.center.z == -6,
            "An older receipt suppressed the lost final pose");
    receive(retry);
    world.step();
    const auto quiet = world.snapshot(observer);
    require(quiet.vehicles.empty(), "Confirmed stopped car never became silent");
    receive(quiet);
    playback.apply(client, double(quiet.tick) / 60 + 1);
    require(client.vehicles->count() == 2 && client.vehicles->pose(0).chassis.center.z == 0 &&
            client.vehicles->pose(1).chassis.center.z == -6 && client.vehicles->velocity(1) == glm::vec3(0),
            "Partial playback lost a retained car or its confirmed final stop");
    for (std::size_t wheel = 0; wheel < pose.wheels.size(); ++wheel)
        require(glm::distance(glm::vec3(client.vehicles->pose(1).wheels[wheel][3]),
                              glm::vec3(pose.wheels[wheel][3])) < .001f,
                "Final stopped wheel poses were not retained");
    const auto lateObserver = world.join();
    const auto late = world.snapshot(lateObserver);
    require(late.vehicles.size() == 2 && late.vehicles[1].chassis.center.z == -6,
            "Late join lost a car moved before it connected");
}
void panelInteractions(const Options& o) {
    using Part=viewer::VehiclePart;
    Scene server(o),client(o);
    openGround(server);
    auto& cars=*server.vehicles;
    std::size_t type=0;
    while (type<cars.typeCount() && cars.typeConfig(type).id!="toyota_corolla_1999") ++type;
    cars.add({0,viewer::vehiclePivotHeight,0},0,type);
    server.spawnEye={-1.6f,1.7f,0};
    World world(server);
    const auto id=world.join();
    const auto& player=world.players().at(id);
    for (int i=0;i<30;++i) world.step();
    Snapshots playback;
    const auto receive=[&] {
        const auto snapshot=wire(world.snapshot(id));
        const double now=double(snapshot.tick)/60;
        require(playback.push(snapshot,now),"Rejected vehicle panels");
        playback.apply(client,now);
        require(client.vehicles->panels(0)==cars.panels(0),"Panel pose lost in playback");
        world.submit(id,Commands{{},snapshot.tick});
    };
    receive();
    Command c;
    c.objectHandling=true;
    c.slot=static_cast<std::uint8_t>(player.weapons.slot());
    c.movement.yawDegrees=0;
    const auto send=[&] {
        ++c.sequence;
        const auto bytes=encode(Commands{{c}});
        world.submit(id,std::get<Commands>(decode(bytes.data(),bytes.size())));
        world.step();
        c.inventoryActions.clear();
        c.drag={};
    };
    const auto pull=[&](glm::vec3 point,Part part) {
        c.left=true;
        c.interactionDirection=glm::normalize(point-player.camera.position());
        c.inventoryActions.push_back({viewer::InventoryDragActionKind::HandGrabWorld,0,""});
        send();
        const auto held=player.interaction.grabbedPanel();
        require(held && held->second==part,"Server missed freehand vehicle grab");
        const auto grip=wire(world.snapshot(id)).players.front().grip;
        require(grip && grip->space==PlayerGrip::Space::WorldPanel,"A vehicle panel grip must lock camera pitch on foot");
        c.drag.y=-74;
        for (int i=0;i<15;++i) send();
        c.left=false;
        c.inventoryActions.push_back({viewer::InventoryDragActionKind::HandRelease,0,""});
        send();
        require(!player.interaction.grabbing() && cars.panels(0).travel[viewer::partIndex(part)]>100,
                "Hand release lost parked panel position");
        receive();
    };
    pull({-.6f,1.16f,0},Part::LeftGlass);
    pull({-.74f,.79f,.25f},Part::FrontLeft);
    cars.breakPane(0,Part::WindshieldRight);
    cars.movePanel(0,Part::Trunk,150);
    send();
    receive();
    send();
    require(world.snapshot(id).vehicles.empty(),"Acknowledged parked panels kept resending");
    server.spawnEye.x=-6;
    const auto late=world.join();
    require(wire(world.snapshot(late)).vehicles.at(0).panels==cars.panels(0),"Late join lost panel state");
}
void contextBoarding(const Options& o) {
    using Part=viewer::VehiclePart;
    Scene scene(o);
    openGround(scene);
    auto& cars=*scene.vehicles;
    std::size_t type=0;
    while (type<cars.typeCount() && cars.typeConfig(type).id!="toyota_corolla_1999") ++type;
    cars.add({0,viewer::vehiclePivotHeight,0},0,type);
    scene.spawnEye={-1.6f,1.7f,.19f};
    World world(scene);
    const auto id=world.join();
    const auto press=[&](std::uint32_t actor,glm::vec3 target,int frames) {
        const auto& player=world.players().at(actor);
        const auto aim=player.camera.aimed(target-player.camera.position());
        Command command;
        command.movement.yawDegrees=aim.yawDegrees();
        command.pitch=aim.pitchDegrees();
        command.contextAction=true;
        command.sequence=player.resolved+1;
        const auto bytes=encode(Commands{{command}});
        const auto commands=std::get<Commands>(decode(bytes.data(),bytes.size()));
        world.submit(actor,commands);
        world.submit(actor,commands);
        for (int i=0;i<frames;++i) world.step();
    };
    const glm::vec3 door(-.80f,.76f,.19f), glass(-.67f,1.13f,0);
    press(id,door,80);
    const auto crossing=wire(world.snapshot(id)).players.front();
    require(crossing.seat==0 && crossing.vehicleClimb && !crossing.driving,
            "One Enter did not start a physical server crossing");
    for (int i=0;i<100;++i) world.step();
    require(!cars.panels(0).travel[viewer::partIndex(Part::FrontLeft)] &&
            world.snapshot(id).players.front().seat==0,"Server entry failed to close the door");
    scene.spawnEye.x-=1;
    const auto other=world.join();
    press(other,door,50);
    require(world.snapshot(other).players.back().vehicle==noVehicle && !cars.panels(0).changed(),
            "An occupied seat was opened or stolen");
    world.leave(other);
    press(id,glass,60);
    require(cars.panels(0).travel[viewer::partIndex(Part::LeftGlass)]==255 &&
            !cars.panels(0).travel[viewer::partIndex(Part::FrontLeft)],"Server glass action opened door");
    press(id,glass,60);
    require(!cars.panels(0).changed(),"Server could not raise the lowered glass");
    press(id,door,98);
    const auto landing=world.players().at(id).controller.feet();
    for (int i=0;i<60;++i) world.step();
    require(world.snapshot(id).players.front().vehicle==noVehicle && !cars.panels(0).changed(),
            "Enter did not walk out and shut the door on the server");
    require(glm::distance(landing,world.players().at(id).controller.feet())<.05f,
            "The closing door pushed the player away from the landing");

    vehicle_fixture::approach(scene,viewer::vehicleTrunk,2);
    cars.movePanel(0,Part::Trunk,0);
    const auto luggage=world.join();
    const auto& layout=cars.panelLayout(0);
    const auto lid=std::find_if(layout.areas.begin(),layout.areas.end(),[](const auto& a){return a.part==Part::Trunk;});
    press(luggage,cars.pose(0).chassis.center+lid->point(.5f,.7f),180);
    const auto seated=wire(world.snapshot(luggage));
    require(seated.players.back().seat==viewer::vehicleTrunk && !seated.players.back().vehicleClimb &&
            seated.vehicles.at(0).panels.travel[viewer::partIndex(Part::Trunk)]==255,
            "Entering the trunk must leave its lid open on the server and replicas");
    press(luggage,{0,2,0},130);
    require(world.snapshot(luggage).players.back().vehicle==noVehicle && !cars.panels(0).changed(),
            "Enter in the trunk must climb out and close the lid");
}
void seatReservations(const Options& o) {
    using Use = viewer::VehicleUse;
    Scene scene(o);
    openGround(scene);
    auto& cars = *scene.vehicles;
    cars.add({0, viewer::vehiclePivotHeight, 0});
    const auto enter = vehicle_fixture::approach(scene, 0);
    viewer::FPSController passenger, visitor;
    viewer::Camera passengerView, visitorView;
    require(visitor.spawn(scene.spawnEye, *scene.collision), "Driver door spawn");
    VehicleSeats seats(scene);
    seats.assign(1, 0, 1, passenger, passengerView);
    Command across;
    across.movement.yawDegrees = -90;
    across.movement.right = -1;
    Use motion;
    for (int i = 0; i < 16; ++i)
        seats.move(1, tickSeconds, across, passenger, passengerView, true, motion);
    require(seats.seat(1) == 1 && seats.access(1).climb &&
            seats.access(1).climb->route == viewer::VehicleRoute::across, "Missing in-flight seat change");
    for (const auto seat : {0, 1})
        rejects([&] { seats.assign(2, 0, seat, visitor, visitorView); }, "Assigned a reserved seat");
    const Use board{Use::enter, {0, 0}, viewer::VehiclePart::FrontLeft};
    auto use = board;
    require(!seats.move(2, tickSeconds, enter, visitor, visitorView, true, use) &&
            seats.car(2) == noVehicle && use.kind == Use::none, "Boarding stole a seat during a transfer");
    seats.leave(1);
    require(!seats.occupied(0), "Disconnect during a transfer retained a reservation");
    use = board;
    require(seats.move(2, tickSeconds, enter, visitor, visitorView, true, use) && seats.access(2).climb,
            "Released destination seat was unavailable");
    // Close the door before the visitor crosses the sill.
    cars.movePanel(0, viewer::VehiclePart::FrontLeft, 0);
    require(seats.move(2, tickSeconds, {}, visitor, visitorView, true, use) &&
            seats.car(2) == noVehicle && !seats.occupied(0) && visitor.grounded() && use.kind == Use::none,
            "Interrupted entry did not release the seat and return the player to the ground");
    seats.assign(3, 0, 1, passenger, passengerView);
    require(seats.seat(3) == 1, "Disconnected player retained the original seat");
    cars.movePanel(0, viewer::VehiclePart::FrontLeft, 255);
    use = board;
    require(!seats.move(2, tickSeconds, enter, visitor, visitorView, false, use) &&
            seats.car(2) == noVehicle && use.kind == Use::none, "Queued Enter bypassed disabled boarding");
    require(!seats.move(2, tickSeconds, {}, visitor, visitorView, true, use),
            "Cancelled boarding restarted without another request");
}
void seatedExertion(const Options& o) {
    Scene scene(o); openGround(scene); scene.vehicles->add({0, .8f, 0});
    viewer::FPSController controller;
    require(controller.spawn(scene.spawnEye, *scene.collision), "Seat exertion fixture must spawn");
    auto movement = controller.movementState(); movement.exertion = {.2f, 1.5f, 2};
    controller.restoreMovement(movement);
    viewer::Camera camera; camera.setPosition(controller.eyePosition());
    VehicleSeats seats(scene);
    seats.assign(1,0,0,controller,camera);
    for (int i = 0; i < 120; ++i) {
        seats.updateSeat(1, controller, camera);
        controller.restSeated(tickSeconds);
    }
    const auto exertion = controller.exertion();
    require(std::abs(exertion.stamina - .2166667f) < .0001f && std::abs(exertion.strain - 1.49875f) < .00002f &&
            std::abs(exertion.load - .7357589f) < .0001f,
            "Repeated seat positioning must preserve stamina and strain recovery and decaying load");
    const auto exit = viewer::vehicleExitState(*scene.vehicles,0,0,*scene.collision,controller);
    require(exit.has_value(), "Rested player must have a clear exit");
    controller.restoreMovement(*exit);
    seats.leave(1);
    require(controller.exertion().stamina == exertion.stamina && controller.exertion().strain == exertion.strain &&
            controller.exertion().load == exertion.load, "Exiting a car must preserve exertion");
}
void floodedPassenger(const Options& o) {
    Scene scene(o), client(o);
    openGround(scene,5);
    scene.vehicles->add({0,.68f,0});
    auto enter = vehicle_fixture::approach(scene,1);
    World world(scene);
    const auto id = world.join();
    Prediction prediction;
    vehicle_fixture::walk(world,id,enter);
    // Board on land, then submerge the parked vehicle.
    auto submerged = scene.vehicles->pose(0);
    submerged.chassis.center.x += 10;
    for (auto& wheel : submerged.wheels) wheel[3].x += 10;
    scene.vehicles->setPose(0,submerged,{});
    world.step();
    const auto seated = world.snapshot(id).players.front();
    require(seated.vehicle == 0 && seated.seat == 1 && seated.movement.water.breath == viewer::PlayerWater::fullBreath,
            "Exterior water reached the passenger before cabin flooding");
    auto pose = scene.vehicles->pose(0);
    pose.water = {1,true};
    scene.vehicles->setPose(0,pose,{});
    for (int i=0; i<120; ++i) world.step();
    const auto snapshot = wire(world.snapshot(id));
    const auto& player = snapshot.players.front();
    require(player.movement.water.breath < 23.1f && !player.movement.water.swimming,
            "Server seat updates reset breath or activated swimming in the cabin");
    Snapshots playback;
    const auto now = double(snapshot.tick)/60;
    playback.push(snapshot,now);
    playback.apply(client,now);
    const auto water = client.vehicles->pose(0).water;
    require(water.stalled && water.fill == 1 && !client.vehicles->simulating(0),
            "Replica failed to adopt the authoritative flood state");
    auto initial = player; initial.resolved = 0;
    prediction.reconcile(initial,*client.collision);
    prediction.advance({},*client.collision);
    require(prediction.controller().water().breath < player.movement.water.breath,
            "Client predicted air in the flooded passenger seat");
    for (int i=0; i<60*25; ++i) world.step();
    const auto trapped = world.snapshot(id).players.front();
    require(trapped.health < 1 && trapped.movement.water.breath == 0, "Trapped passenger avoided hypoxia");
    enter.sequence = world.players().at(id).resolved+1;
    enter.movement = {};
    enter.movement.crouch = enter.movement.jump = true;
    world.submit(id,Commands{{enter}});
    for (int i=0; i<6; ++i) world.step();
    const auto escaped = wire(world.snapshot(id)).players.front();
    require(escaped.vehicle == noVehicle && escaped.movement.water.swimming && escaped.movement.water.breath == 0,
            "Emergency escape lost the passenger's breath state");
}
void movingExit(const Options& o, bool byHand) {
    Scene scene(o);
    openGround(scene);
    auto& cars = *scene.vehicles;
    cars.add({0,viewer::vehiclePivotHeight,0});
    auto approach = vehicle_fixture::approach(scene,0);
    World world(scene);
    const auto id = world.join();
    vehicle_fixture::walk(world,id,approach);
    const auto part = viewer::VehiclePart::FrontLeft;
    cars.movePanel(0,part,0);
    vehicle_fixture::drive(world,id);
    require(world.snapshot(id).players.front().driving,"Expected driver before moving exit");
    cars.setPose(0,cars.pose(0),{0,0,-24});
    const auto& layout = cars.panelLayout(0);
    const auto& leaf = *std::find_if(layout.areas.begin(),layout.areas.end(),[&](const auto& a){return a.part==part;});
    const auto& player = world.players().at(id);
    const auto panel = [&] {
        const auto box = cars.pose(0).chassis;
        return player.camera.aimed(box.center+box.rotation*leaf.point(.63f,.44f)-player.camera.position());
    };
    const auto step = [&](Command command) {
        command.sequence = player.resolved+1;
        const auto bytes = encode(Commands{{command}});
        world.submit(id,std::get<Commands>(decode(bytes.data(),bytes.size())));
        world.step();
    };
    Command stop;
    stop.movement.yawDegrees = panel().yawDegrees();
    stop.pitch = panel().pitchDegrees();
    stop.contextAction = true;
    step(stop);
    const auto seated = world.snapshot(id).players.front();
    require(seated.vehicle==0 && !seated.driving && !seated.vehicleClimb && !cars.panels(0).travel[0],
            "Enter aimed at the door while driving must only stop driving");
    Command open;
    open.movement.yawDegrees = panel().yawDegrees();
    open.pitch = panel().pitchDegrees();
    open.objectHandling = open.left = byHand;
    bool crossing = false;
    for (int i=0; i<100; ++i) {
        open.contextAction = !byHand && i==0;
        open.drag.y = byHand && i<12 ? 18.f : 0;
        step(open);
        const auto state = wire(world.snapshot(id)).players.front();
        if (state.vehicleClimb) crossing |= state.vehicleClimb->route==viewer::VehicleRoute::bailout;
        if (!state.physical) continue;
        require(crossing && state.vehicle==noVehicle && !state.movement.grounded &&
                state.movement.horizontalVelocity.y < -6 && state.movement.horizontalVelocity.x < -1,
                "Moving door exit lost the outward jump or the car's speed");
        require(player.shots==0,"A manual door push fired a weapon");
        return;
    }
    throw std::runtime_error(byHand ? "Manual moving exit never launched" : "Enter moving exit never launched");
}

void leaningAndFiring(const Options& o) {
    Scene scene(o); openGround(scene); scene.vehicles->add({0,.8f,0});
    auto approach = vehicle_fixture::approach(scene,0);
    World world(scene); const auto id = world.join();
    vehicle_fixture::walk(world,id,approach);
    Command c; c.sequence = vehicle_fixture::drive(world,id);
    require(world.snapshot(id).players.front().driving, "Lean fixture must drive");
    c.movement.lean = 1; c.movement.forward = 1;
    for (int i=0; i<30; ++i) { ++c.sequence; world.submit(id,Commands{{c}}); world.step(); }
    const auto& player = world.players().at(id);
    const auto seat = viewer::vehicleSeat(*scene.vehicles,0,0);
    require(player.controller.lean() == 1 && player.camera.position().x > seat.x+.34f,
        "Driving must retain the leaned eye after every seat update");
    require(wire(world.snapshot(id)).players.front().movement.lean == 1, "Driver lean lost on wire");
    const auto shots = player.shots;
    c.left = true; c.firearmShot = FirearmShot{0,{}}; ++c.sequence;
    world.submit(id,Commands{{c}}); world.step();
    require(player.shots == shots+1, "A leaned driver must be able to fire the equipped firearm");
    c.left = false; c.firearmShot.reset(); c.movement.lean = 0;
    for (int i=0; i<20; ++i) { ++c.sequence; world.submit(id,Commands{{c}}); world.step(); }
    require(player.controller.lean() == 0 && glm::distance(player.camera.position(),viewer::vehicleSeat(*scene.vehicles,0,0))<.001f,
        "Releasing seated lean must restore the seat eye while moving");
    viewer::VehiclePlayer local;
    viewer::Camera camera; local.followCar(0,*scene.vehicles,camera);
    local.updateLean(.25f,-1,*scene.vehicles,camera,*scene.collision);
    require(local.lean() == -1 && glm::distance(camera.position(),local.eyePosition(*scene.vehicles)) < .001f,
        "Standalone driver camera must follow leaned eye");
    local.toggleThirdPerson(*scene.vehicles,camera,*scene.collision);
    require(camera.rollDegrees() == 0 && glm::distance(camera.position(),local.eyePosition(*scene.vehicles)) > 1,
        "Driving orbit must stay separate from occupant lean");
}
void seatedGunSelection(const Options& o) {
    for (const std::size_t seat : {0u,1u}) {
        Scene scene(o); openGround(scene); scene.vehicles->add({0,.68f,0});
        const auto approach = vehicle_fixture::approach(scene,seat);
        World world(scene); const auto id = world.join();
        const auto sequence = vehicle_fixture::walk(world,id,approach);
        require(world.snapshot(id).players.front().seat == seat, "Gun selection fixture must occupy the requested seat");
        const auto& player = world.players().at(id);
        const auto shots = player.shots;
        Command c; c.sequence = sequence+1; c.slot = 1;
        for (int i=0; i<600 && player.weapons.slot()!=1; ++i) {
            world.submit(id,Commands{{c}}); world.step(); ++c.sequence;
        }
        require(player.weapons.slot()==1 && !player.weaponSwitch.pending(), "A seated player must be able to draw a firearm");
        c.left = true; c.firearmShot = FirearmShot{1,{}};
        world.submit(id,Commands{{c}}); world.step();
        require(player.shots==shots+1, "Driver and passenger must fire after drawing the gun in their seat");
    }
}
void emergencyExit(const Options& o) {
    using Part = viewer::VehiclePart;
    using Route = viewer::VehicleRoute;
    Scene scene(o);
    openGround(scene);
    auto& cars = *scene.vehicles;
    std::size_t type = 0;
    while (type < cars.typeCount() && cars.typeConfig(type).id != "toyota_corolla_1999") ++type;
    cars.add({0,viewer::vehiclePivotHeight,0},0,type);
    World world(scene);
    const auto left = vehicle_fixture::approach(scene,0);
    const auto driver = world.join();
    vehicle_fixture::walk(world,driver,left);
    const auto right = vehicle_fixture::approach(scene,1,1);
    const auto passenger = world.join();
    vehicle_fixture::walk(world,passenger,right);
    cars.movePanel(0,Part::FrontLeft,0);
    cars.movePanel(0,Part::FrontRight,0);
    Command c;
    c.sequence = world.players().at(driver).resolved;
    const auto send = [&] {
        ++c.sequence;
        const auto bytes = encode(Commands{{c}});
        world.submit(driver,std::get<Commands>(decode(bytes.data(),bytes.size())));
        world.step();
    };
    const auto state = [&] { return wire(world.snapshot(driver)).players.front(); };
    require(state().seat==0 && world.snapshot(passenger).players.back().seat==1,"Missing two-seat fixture");
    c.movement.right = 1;
    for (int i=0;i<20;++i) send();
    require(!state().vehicleClimb,"Seat change displaced a passenger");
    c.movement = {};
    c.movement.yawDegrees = 180;
    c.left = true;
    c.firearmShot = FirearmShot{0,{}};
    send();
    require(cars.panels(0).brokenPane(Part::LeftGlass) && !cars.panels(0).brokenPane(Part::RightGlass),
            "Server did not trace a shot out through the driver window");
    const auto events = wire(world.snapshot(passenger)).sounds;
    require(std::count_if(events.begin(), events.end(), [](const auto& event) {
        return event.kind == SoundKind::impact && event.impact.shatter && event.impact.material == viewer::AcousticMaterial::glass;
    }) == 1, "Passenger missed a vehicle window shattering on the wire");
    c.left = false;
    c.firearmShot.reset();
    world.leave(passenger);
    c.movement = {};
    c.movement.right = 1;
    for (int i=0;i<16;++i) send();
    const auto shifting = state();
    require(shifting.vehicleClimb && shifting.vehicleClimb->route == Route::across && shifting.seat==0,
            "Seat change was not replicated before handoff");
    c.movement = {};
    for (int i=0;i<60;++i) send();
    require(state().seat==1 && !state().driving && !state().vehicleClimb,"Seat transfer did not commit");
    c.movement.yawDegrees = 0;
    c.punchWindow = true;
    send();
    const auto hit = state();
    require(hit.vehicleStrike && hit.vehicleStrike->pane==Part::RightGlass && !cars.panels(0).brokenPane(Part::RightGlass),
            "Strike was not replicated before contact");
    c.punchWindow = false;
    for (int i=0;i<32;++i) send();
    require(!state().vehicleStrike && cars.panels(0).brokenPane(Part::RightGlass) && state().shots==1,
            "Server did not break the second window with an unarmed strike");
    c.movement.forward = 1;
    for (int i=0;i<16;++i) send();
    const auto climbing = state();
    require(climbing.vehicleClimb && climbing.vehicleClimb->route==Route::sideWindow &&
            climbing.vehicleClimb->exiting && climbing.seat==1,"Window route did not survive the wire");
    c.movement = {};
    for (int i=0;i<95;++i) send();
    const auto outside = state();
    require(outside.vehicle==noVehicle && outside.movement.grounded && outside.movement.feet.x>1,
            "Server did not release the passenger onto the right side");
}
void upperWindow(const Options& o) {
    Scene scene(o);
    openGround(scene);
    auto& cars = *scene.vehicles;
    cars.add({0,viewer::vehiclePivotHeight,0});
    const auto enter = vehicle_fixture::approach(scene,0);
    World world(scene);
    const auto id = world.join();
    vehicle_fixture::walk(world,id,enter);
    cars.movePanel(0,viewer::VehiclePart::FrontLeft,0);
    auto pose = cars.pose(0);
    pose.chassis.center.y = .85f;
    pose.chassis.rotation = glm::angleAxis(glm::half_pi<float>(),glm::vec3(0,0,1));
    cars.setPose(0,pose,{});
    cars.breakPane(0,viewer::VehiclePart::RightGlass);
    Command c;
    c.sequence = world.players().at(id).resolved;
    const auto hold = [&](int frames) {
        for (int i=0;i<frames;++i) {
            ++c.sequence;
            const auto bytes = encode(Commands{{c}});
            world.submit(id,std::get<Commands>(decode(bytes.data(),bytes.size())));
            world.step();
        }
        return wire(world.snapshot(id)).players.front();
    };
    c.pitch = 78;
    c.movement.forward = 1;
    const auto upper = hold(100);
    require(upper.vehicle==0 && upper.seat==1 && !upper.vehicleClimb,
            "Looking up must reach the upper seat without continuing through its window");
    c.movement.forward = 0;
    hold(1);
    c.movement.forward = 1;
    const auto exit = hold(18);
    require(exit.vehicleClimb && exit.vehicleClimb->route==viewer::VehicleRoute::sideWindow,
            "Server did not use camera pitch to select the overhead opening");
    c.movement.forward = 0;
    const auto outside = hold(90);
    require(outside.vehicle==noVehicle && outside.movement.feet.y>1,
            "Upper window did not release the passenger onto the car");
}
void chaseCameraAim(const Options& o) {
    Scene scene(o); openGround(scene); scene.vehicles->add({0,.8f,0});
    viewer::VehiclePlayer occupant; viewer::Camera view;
    occupant.followCar(0,*scene.vehicles,view,0);
    view.setOrientation(12,21);
    const auto windowAim = view.direction();
    occupant.followCar(0,*scene.vehicles,view,0,viewer::VehicleClimb{{},1,false,viewer::VehicleRoute::across});
    occupant.updateCamera(*scene.vehicles,view,*scene.collision);
    const auto eye = view.position();
    occupant.followCar(0,*scene.vehicles,view,1);
    require(glm::distance(eye,view.position())<.001f && glm::dot(windowAim,view.direction())>.9999f,
            "Passenger seat handoff jumped or reset the player's aim");
    const auto seated = occupant.firingCamera(*scene.vehicles,view,*scene.collision);
    require(seated.position()==occupant.eyePosition(*scene.vehicles) && seated.direction()==view.direction(),
        "First-person shooting must retain seat eye and direction");
    occupant.toggleThirdPerson(*scene.vehicles,view,*scene.collision);
    view.setPosition({0,3,5}); view.setOrientation(-90,0);
    viewer::Model cover;
    viewer::Primitive p;
    for (const auto point : {glm::vec3(-20,0,-10),{20,0,-10},{20,10,-10},{-20,10,-10}}) {
        viewer::Vertex v; v.position=point; p.vertices.push_back(v);
    }
    p.indices={0,1,2,0,2,3}; cover.primitives.push_back(p); cover.draws.push_back({0,glm::mat4(1),"wall"});
    scene.collision->setRuntimeGeometry(cover);
    const auto aim = occupant.firingCamera(*scene.vehicles,view,*scene.collision);
    require(aim.position()==occupant.eyePosition(*scene.vehicles) && glm::distance(aim.position(),view.position())>2,
        "Chase-camera bullets must start at the occupant rather than the orbit camera");
    const float distance = (-10-aim.position().z)/aim.direction().z;
    const auto hit = aim.position()+aim.direction()*distance;
    require(glm::distance(hit,glm::vec3(0,3,-10))<.01f, "Seated aim must converge on the chase crosshair's wall contact");
    const auto enemyAim = occupant.firingCamera(*scene.vehicles,view,*scene.collision,8);
    const auto enemy = view.position()+view.direction()*8.f;
    require(glm::dot(enemyAim.direction(),glm::normalize(enemy-enemyAim.position())) > .99999f,
        "A displayed enemy must take precedence over scenery behind the crosshair");
    // Low cover blocks the actual shot even when the elevated camera sees over it.
    for (auto& vertex : cover.primitives[0].vertices) {
        vertex.position.z=-2;
        if (vertex.position.y>0) vertex.position.y=2.5f;
    }
    scene.collision->setRuntimeGeometry(cover);
    require(!scene.collision->lineOfSight(aim.position(),hit), "Seat-based shots must respect intervening cover");
    require(scene.collision->lineOfSight(view.position(),glm::vec3(0,3,-10)), "Chase fixture must see over the low cover");
}
void ownershipAndDriving(const Options& o) {
    Scene scene(o); openGround(scene); scene.vehicles->add({0, .8f, 0});
    auto enter = vehicle_fixture::approach(scene,0);
    World world(scene);
    const auto first = world.join();
    scene.spawnEye.x -= 1;
    const auto second = world.join();
    vehicle_fixture::walk(world,first,enter,second);
    auto state = wire(world.snapshot(first));
    require(state.players[0].vehicle == 0 && !state.players[0].driving && !state.players[0].vehicleClimb &&
            !scene.vehicles->simulating(0) && state.players[1].vehicle == noVehicle,
            "Walk-in admission must reserve only one seat and keep the car parked");
    require(glm::distance(world.players().at(first).camera.position(), viewer::vehicleSeat(*scene.vehicles,0,0)) < .001f,
            "Driver camera must follow the physical seat");
    auto sequence = vehicle_fixture::drive(world,first);
    require(wire(world.snapshot(first)).players[0].driving,"Duplicate Enter must enable driving exactly once");
    Command drive; drive.movement.forward = 1; drive.left = true; drive.reload = true; drive.slot = 2; drive.slot = static_cast<std::uint8_t>(viewer::handlingSlot);
    for (int i = 0; i < 120; ++i) {
        drive.sequence = ++sequence;
        world.submit(first, Commands{{drive}}); world.step();
    }
    require(scene.vehicles->pose(0).chassis.center.z < -4 && -scene.vehicles->velocity(0).z > 4,
            "Server driving must use physical forward thrust");
    require(world.players().at(first).shots == 0 && world.players().at(first).weapons.slot() == 0 &&
            !world.players().at(first).interaction.heldBox(), "Driving must reject unreported firing and object grabbing");
    auto moving = wire(world.snapshot(first));
    Scene client(o); Snapshots playback; playback.push(moving, 0); playback.apply(client, 0);
    require(client.vehicles->count() == 1 && glm::distance(client.vehicles->pose(0).chassis.center,
            scene.vehicles->pose(0).chassis.center) < .001f, "Late join lost the moving car");
    for (std::size_t i = 0; i < 4; ++i)
        require(glm::distance(glm::vec3(client.vehicles->pose(0).wheels[i][3]),
                glm::vec3(scene.vehicles->pose(0).wheels[i][3])) < .001f, "Late join lost wheel suspension poses");
    Prediction prediction; auto initialDriver = moving.players[0]; initialDriver.resolved = 0;
    prediction.reconcile(initialDriver, *client.collision);
    const auto seated = prediction.eye();
    prediction.advance(drive, *client.collision);
    require(prediction.eye() == seated, "Driving input must not predict walking through the car");
    drive.contextAction = true; drive.sequence = ++sequence;
    world.submit(first, Commands{{drive}}); world.step();
    require(world.snapshot(first).players[0].vehicle == 0 && !world.snapshot(first).players[0].driving,
            "Enter must stop driving without ejecting the driver");
    sequence = vehicle_fixture::drive(world,first);
    // Packet starvation neutralizes thrust and applies brakes without freeing
    // the seat. A real disconnect frees it and leaves the parked car replicated.
    for (int i = 0; i < 240; ++i) world.step();
    require(glm::length(scene.vehicles->velocity(0)) < .4f && world.snapshot(first).players[0].vehicle == 0,
            "Timed-out controls must stop the car and retain seat ownership");
    vehicle_fixture::drive(world,first);
    require(!world.snapshot(first).players[0].driving && world.snapshot(first).players[0].vehicle==0,
            "Stopping driving must retain driver seat");
    vehicle_fixture::leave(world,first,enter);
    require(world.snapshot(first).players[0].vehicle == noVehicle, "Walk out onto clear ground");
    vehicle_fixture::walk(world,first,enter);
    require(world.snapshot(first).players[0].vehicle == 0, "Stopped driver must be able to re-enter");
    world.leave(first);
    require(world.snapshot(second).players[0].vehicle == noVehicle && world.snapshot(second).vehicles.size() == 1,
            "Disconnect must release the seat without deleting the car");
    // A fresh player can claim the released car; observers cannot steal it by
    // sending throttle without first obtaining the driver's seat.
    enter = vehicle_fixture::approach(scene,0,2);
    const auto third = world.join();
    vehicle_fixture::walk(world,third,enter);
    require(world.snapshot(third).players.back().vehicle == 0, "Disconnected driver left a stale seat reservation");
}
void pressRadio(World& world, std::uint32_t id) {
    Command press;
    press.sequence = world.players().at(id).resolved + 1;
    press.toggleRadio = true;
    const auto bytes = encode(Commands{{press}});
    const auto commands = std::get<Commands>(decode(bytes.data(), bytes.size()));
    world.submit(id, commands);
    world.submit(id, commands); // The redundant copy and subsequent held inputs must not toggle again.
    for (int i = 0; i < 6; ++i) world.step();
    require(world.players().at(id).resolved == press.sequence, "Radio request was not consumed");
}
void luggage(const Options& o) {
    Scene scene(o); openGround(scene); scene.vehicles->add({0,.68f,0});
    auto enter = vehicle_fixture::approach(scene,viewer::vehicleTrunk);
    World world(scene);
    const auto id = world.join();
    // Looking above the car misses the lid. Repeating movement at a
    // closed lid must not reserve the trunk or any of the passenger seats.
    vehicle_fixture::drive(world,id);
    scene.vehicles->movePanel(0,viewer::VehiclePart::Trunk,0);
    vehicle_fixture::walk(world,id,enter);
    require(world.snapshot(id).players[0].vehicle==noVehicle,"Boarded through closed trunk");
    scene.vehicles->movePanel(0,viewer::VehiclePart::Trunk,255);
    enter.sequence = world.players().at(id).resolved;
    for (int i=0;i<24;++i) {
        ++enter.sequence;
        world.submit(id,Commands{{enter}}); world.step();
    }
    const auto crossing=wire(world.snapshot(id));
    const auto& person=crossing.players[0];
    require(person.vehicle==0 && person.seat==viewer::vehicleTrunk && person.vehicleClimb &&
            !person.vehicleClimb->exiting && person.vehicleClimb->progress>0 && !person.driving,
            "Missing authoritative trunk climb");
    Scene client(o); Snapshots playback;
    playback.push(crossing,0); playback.apply(client,0);
    viewer::Camera camera;
    viewer::VehiclePlayer local;
    local.followCar(0,*client.vehicles,camera,person.seat,person.vehicleClimb,person.driving);
    require(glm::distance(local.eyePosition(*client.vehicles),world.players().at(id).camera.position())<.01f,
            "Replicated crossing camera disagrees with server");
    for (int i=0;i<60;++i) world.step();
    const auto seated=wire(world.snapshot(id)).players[0];
    require(!seated.vehicleClimb && seated.movement.stance==viewer::PlayerStance::Prone &&
            seated.seat==viewer::vehicleTrunk && !scene.vehicles->simulating(0),"Trunk posture or parked physics lost");
    pressRadio(world, id);
    require(!scene.vehicles->radioOn(0), "Luggage compartment had control of the radio");
    auto backOut=enter;
    backOut.movement.forward=-1;
    vehicle_fixture::walk(world,id,backOut);
    require(world.snapshot(id).players[0].vehicle==noVehicle,"Backing out of the trunk failed");
}
void passengerOnly(const Options& o) {
    Scene scene(o); openGround(scene); scene.vehicles->add({0,.68f,0});
    const auto enter=vehicle_fixture::approach(scene,1);
    World world(scene); const auto player=world.join();
    vehicle_fixture::walk(world,player,enter);
    vehicle_fixture::drive(world,player);
    require(world.snapshot(player).players[0].seat==1 && !scene.vehicles->simulating(0),
            "Passenger entry activated driving physics");
    world.leave(player);
    require(!scene.vehicles->simulating(0),"Passenger disconnect activated driving physics");
}
void keiTruck(const Options& o) {
    Scene scene(o); openGround(scene);
    std::size_t type = 0;
    while (type < scene.vehicles->typeCount() && scene.vehicles->typeConfig(type).id != "japanese_kei_truck_1990s") ++type;
    require(type < scene.vehicles->typeCount(), "Truck missing from shared vehicle catalog");
    scene.vehicles->add({0,viewer::vehiclePivotHeight,0},0,type);
    World world(scene);
    std::vector<std::uint32_t> occupants;
    for (std::size_t seat=0;seat<2;++seat) {
        const auto enter=vehicle_fixture::approach(scene,seat,int(seat));
        const auto id=world.join(); occupants.push_back(id);
        vehicle_fixture::walk(world,id,enter);
        const auto snapshot=wire(world.snapshot(id));
        require(snapshot.players.back().vehicle==0 && snapshot.players.back().seat==seat,
                "Truck cab door did not admit its driver/passenger");
    }
    const auto enter=vehicle_fixture::approach(scene,0,2);
    const auto extra=world.join();
    vehicle_fixture::walk(world,extra,enter);
    require(world.snapshot(extra).players.back().vehicle==noVehicle, "Truck admitted a third occupant");
    const auto start=vehicle_fixture::drive(world,occupants[0]);
    for (std::uint64_t sequence=start+1;sequence<=start+120;++sequence) {
        Command drive; drive.sequence=sequence; drive.movement.forward=1;
        world.submit(occupants[0],Commands{{drive}}); world.step();
    }
    require(scene.vehicles->pose(0).chassis.center.z < -4, "Server did not drive the new truck");
    const auto snapshot=wire(world.snapshot(occupants[0]));
    Scene client(o); Snapshots playback; playback.push(snapshot,0); playback.apply(client,0);
    require(client.vehicles->type(0)==type && client.vehicles->config(0).seats.size()==2,
            "Truck type and two-seat configuration did not survive late join");
}
void passengers(const Options& o) {
    Scene scene(o); openGround(scene); scene.vehicles->add({0,.8f,0},0,1);
    World world(scene);
    for (int i=0;i<120;++i) world.step();
    std::vector<std::uint32_t> occupants;
    for (std::size_t seat=0;seat<4;++seat) {
        const auto enter=vehicle_fixture::approach(scene,seat,int(seat));
        const auto id=world.join(); occupants.push_back(id);
        vehicle_fixture::walk(world,id,enter);
        const auto state=wire(world.snapshot(id));
        require(state.players.back().vehicle==0 && state.players.back().seat==seat,
                "Each door must admit one player to its configured seat, with no fallback to another seat");
        require(!state.vehicles.at(0).radioOn, "Boarding switched on the radio");
    }
    pressRadio(world, occupants[1]);
    require(scene.vehicles->radioOn(0), "Passenger could not start the radio");
    const auto enter=vehicle_fixture::approach(scene,0,4);
    const auto extra=world.join();
    const auto resolved=vehicle_fixture::walk(world,extra,enter);
    auto snapshot=wire(world.snapshot(extra));
    require(snapshot.players.back().resolved==resolved && snapshot.players.back().vehicle==noVehicle,
            "A fifth player entered an occupied four-seat car through a side door");
    Scene client(o); Snapshots playback; playback.push(snapshot,0); playback.apply(client,0);
    require(client.vehicles->type(0)==1,"Late join lost the configured car type");
    require(client.vehicles->radioOn(0), "Late join missed the car's station");
    pressRadio(world, extra);
    require(scene.vehicles->radioOn(0), "A player on foot controlled a nearby radio");
    pressRadio(world, occupants[1]);
    require(!scene.vehicles->radioOn(0), "Passenger switch repeated or did not reach the server");
    for (auto id : occupants)
        require(!wire(world.snapshot(id)).vehicles.at(0).radioOn, "Occupants heard different radio states");
    playback.push(wire(world.snapshot(extra)), .2);
    playback.apply(client, .2);
    require(!client.vehicles->radioOn(0), "A pedestrian missed the passenger's switch");
    pressRadio(world, occupants[0]);
    require(wire(world.snapshot(occupants[1])).vehicles.at(0).radioOn, "Driver could not restore the station");
    const auto horn = [&](std::uint32_t id, bool down) {
        Command press;
        press.sequence = world.players().at(id).resolved + 1;
        press.horn = down;
        const auto packet = encode(Commands{{press}});
        world.submit(id, std::get<Commands>(decode(packet.data(), packet.size())));
        world.step();
    };
    horn(extra, true);
    horn(occupants[1], true);
    require(!scene.vehicles->hornOn(0), "Pedestrian or passenger sounded the horn");
    horn(occupants[0], true);
    horn(occupants[0], false);
    const auto honk = wire(world.snapshot(extra));
    require(honk.vehicles.at(0).hornOn, "A short tap vanished before the next snapshot");
    playback.push(honk, .4);
    playback.apply(client, .4);
    require(client.vehicles->hornOn(0), "Pedestrian did not hear the driver's horn");
    for (int i = 0; i < 16; ++i) world.step();
    playback.push(wire(world.snapshot(extra)), .7);
    playback.apply(client, .7);
    require(!client.vehicles->hornOn(0), "Released horn was stuck on a replica");
    for (int i = 0; i < 20; ++i) horn(occupants[0], true);
    require(scene.vehicles->hornOn(0), "Holding the horn did not sustain it");
    for (int i = 0; i < 24; ++i) world.step();
    require(!scene.vehicles->hornOn(0), "Timed-out commands left a horn sounding");
    viewer::VehiclePlayer passenger; viewer::Camera camera;
    passenger.followCar(0,*client.vehicles,camera,1);
    require(passenger.occupied() && !passenger.driving() && passenger.toggleThirdPerson(*client.vehicles,camera,*client.collision) && passenger.thirdPerson(),
            "Passenger must have the chase camera without obtaining driver controls");
    require(passenger.toggleThirdPerson(*client.vehicles,camera,*client.collision) && !passenger.thirdPerson(),
            "Passenger must be able to return from chase camera to the same seat");
    camera.look(90,30); const auto direction=camera.direction();
    passenger.updateCamera(*client.vehicles,camera,*client.collision);
    require(glm::distance(camera.position(),viewer::vehicleSeat(*client.vehicles,0,1))<.001f &&
            glm::distance(direction,camera.direction())<.001f,"Passenger mouse look moved the seat or was reset");
    Command driver; driver.sequence=vehicle_fixture::drive(world,occupants[0]); driver.movement.forward=1;
    Command rider; rider.sequence=world.players().at(occupants[1]).resolved; rider.movement.forward=-1; rider.movement.right=1; rider.movement.jump=true;
    rider.left=true; rider.reload=true; rider.slot=2; rider.slot = static_cast<std::uint8_t>(viewer::handlingSlot); rider.pitch=25; rider.movement.yawDegrees=40;
    for (int i=0;i<120;++i) {
        ++driver.sequence; ++rider.sequence;
        world.submit(occupants[0],Commands{{driver}}); world.submit(occupants[1],Commands{{rider}}); world.step();
    }
    require(scene.vehicles->velocity(0).z < -3,"Passenger throttle/brake/steering overrode the driver");
    const auto& seated=world.players().at(occupants[1]);
    require(seated.shots==0 && seated.weapons.slot()==0 && !seated.interaction.heldBox() &&
            std::abs(seated.camera.pitchDegrees()-25)<.001f,"Passenger used weapons/grabbing or lost mouse look");
    world.leave(occupants[2]);
    require(world.snapshot(occupants[0]).players[0].seat==0,"Passenger disconnect removed the driver");
    for (int i=0;i<240;++i) { ++driver.sequence; driver.movement.forward=0; driver.movement.jump=true;
        world.submit(occupants[0],Commands{{driver}}); world.step(); }
    Command neutral; neutral.sequence=++rider.sequence;
    world.submit(occupants[1],Commands{{neutral}}); world.step();
    Command strafe;
    strafe.movement.right=1;
    vehicle_fixture::walk(world,occupants[1],strafe);
    snapshot=wire(world.snapshot(occupants[0]));
    require(snapshot.players[1].vehicle==noVehicle && snapshot.players[0].vehicle==0,
            "Strafing right should release only the passenger's seat beside a stopped car");
}

void extrapolation(const Options& o) {
    Scene scene(o);
    openGround(scene);
    scene.collision->encloseMap();
    Snapshot a; a.tick = 10; a.vehicles.push_back({});
    a.vehicles[0].chassis.center = {0, 1, 0};
    for (auto& wheel : a.vehicles[0].wheels) wheel.center = {0, .5f, 0};
    Snapshot b = a; b.tick = 22; b.vehicles[0].chassis.center.x = 12;
    b.vehicles[0].velocity = {6, 0, 0};
    b.vehicles[0].chassis.rotation = glm::angleAxis(1.f, glm::vec3(0, 1, 0));
    for (auto& wheel : b.vehicles[0].wheels) { wheel.center.x = 12; wheel.rotation = b.vehicles[0].chassis.rotation; }
    Snapshots playback; playback.push(wire(a), 0); playback.push(wire(b), .2); playback.apply(scene, .2);
    const auto pose = scene.vehicles->pose(0);
    require(std::abs(pose.chassis.center.x - 12) < .001f && std::abs(pose.wheels[0][3].x - 12) < .001f &&
            std::abs(glm::length(pose.chassis.rotation) - 1) < .001f, "Car and wheels must publish the latest rigid poses");
    playback.apply(scene, .225);
    const auto predicted = scene.vehicles->pose(0);
    require(std::abs(predicted.chassis.center.x - 12.15f) < .001f &&
            std::abs(predicted.wheels[0][3].x - 12.15f) < .001f &&
            std::abs(glm::dot(predicted.chassis.rotation, glm::angleAxis(1.125f, glm::vec3(0, 1, 0)))) > .99999f,
            "Remote car and wheels must extrapolate position and orientation without a playback buffer");
    require(!playback.push(a, .3), "Old car state replaced a newer snapshot");
    viewer::VehiclePlayer driver; viewer::Camera camera;
    driver.followCar(0, *scene.vehicles, camera);
    require(driver.toggleThirdPerson(*scene.vehicles, camera, *scene.collision) && driver.thirdPerson(),
            "Server-confirmed driver must allow third person");
    driver.followCar(0, *scene.vehicles, camera);
    require(driver.thirdPerson(), "Repeated occupancy snapshots reset camera mode");
    driver.followCar({}, *scene.vehicles, camera);
    require(!driver.thirdPerson() && !driver.toggleThirdPerson(*scene.vehicles, camera, *scene.collision),
            "Leaving the car must reset and disable third person");
}
void parkedRadioLure(const Options& o) {
    Scene scene(o);
    openGround(scene);
    auto& cars = *scene.vehicles;
    cars.add({0, .8f, 0});
    const auto enter = vehicle_fixture::approach(scene, 0);
    World world(scene);
    const auto driver = world.join();
    vehicle_fixture::walk(world, driver, enter);
    pressRadio(world, driver);
    cars.movePanel(0, viewer::VehiclePart::LeftGlass, 255);
    vehicle_fixture::leave(world, driver, enter);
    require(world.snapshot(driver).players.front().vehicle == noVehicle && cars.radioOn(0),
            "The driver did not leave a playing radio behind");
    cars.movePanel(0, viewer::VehiclePart::FrontLeft, 0);
    world.leave(driver);
    // Keep an observer behind the zombie and well outside the radio's range.
    scene.spawnEye = {0, 1.7f, -55};
    const auto observer = world.join();
    auto& model = scene.zombies.assets.emplace_back();
    model.skeleton.resize(1);
    model.boneFrames = {glm::mat4(1), glm::mat4(1)};
    model.frameCount = 2;
    model.duration = 1;
    auto& zombie = scene.zombies.instances.emplace_back();
    zombie.transform = zombie.restTransform = zombie.restRoot = glm::translate(glm::mat4(1), {0,0,-18});
    scene.zombies.rebuildSpatialIndex();
    for (int tick = 0; tick < 150; ++tick) world.step();
    require(zombie.heardNoiseRevision == 1 && zombie.restRoot[3].z > -16 && !cars.simulating(0),
            "An unoccupied parked radio did not lure a zombie on the server");
    const auto snapshot = wire(test_replication::readySnapshot(world, observer));
    require(snapshot.zombies.size() == 1 && snapshot.zombies.front().root[3].z > -16,
            "The observer did not receive the zombie's approach");
}
void zombieImpacts(const Options& o) {
    for (float speed : {1.f, 2.5f, 9.f}) {
        Scene scene(o); openGround(scene); scene.vehicles->add({0, .8f, 0});
        World world(scene); const auto observer = world.join();
        for (int i = 0; i < 120; ++i) world.step();
        scene.zombies.assets.emplace_back();
        auto& asset = scene.zombies.assets[0];
        asset.skeleton.resize(1); asset.boneFrames = {glm::mat4(1), glm::mat4(1)};
        asset.frameCount = 2; asset.duration = 1;
        const auto chassis = scene.vehicles->pose(0).chassis;
        // Start at this fitted model's front bumper, rather than inside a
        // longer car at the old 3.6 m prototype's hardcoded contact position.
        const glm::vec3 contactFeet(chassis.center.x,0,chassis.center.z-chassis.halfExtents.z-viewer::ZombieCrowd::bodyRadius+.02f);
        viewer::ZombieInstance zombie;
        zombie.restRoot = zombie.restTransform = zombie.transform = glm::translate(glm::mat4(1), contactFeet);
        scene.zombies.instances.push_back(zombie); scene.zombies.rebuildSpatialIndex();
        scene.vehicles->drive(0, 0, 0, false);
        scene.vehicles->applyImpulse(0, {0, 0, -1100 * speed}, chassis.center);
        world.step();
        const auto snapshot = wire(test_replication::readySnapshot(world, observer));
        require(snapshot.zombies.size() == 1, "Observer lost the impacted zombie");
        if (speed == 2.5f) {
            const auto pose = world.nextPose(observer);
            const auto& motion = snapshot.zombies[0];
            require(!motion.dead && motion.fallPhase == viewer::ZombieFallPhase::falling &&
                motion.activeAttackRevision && pose && pose->activeAttackRevision == motion.activeAttackRevision &&
                !scene.zombies.ragdollCount(), "A surviving car victim lost its matching living pose");
        } else if (speed < 5) {
            require(!snapshot.zombies[0].dead && scene.zombies.instances[0].restRoot[3].z < contactFeet.z-.01f,
                    "Slow server car impacts must push living zombies");
            require(!scene.zombies.instances[0].vehicleImpactRagdoll, "Slow car pushes must not request faster corpse updates");
        } else {
            const auto initial = world.nextPose(observer);
            require(snapshot.zombies[0].dead && initial && scene.zombies.instances[0].vehicleImpactRagdoll,
                    "Fast server car impacts must replicate ragdolls and their poses");
            world.poseSent(observer, *initial); world.acknowledgePose(observer, {initial->id, initial->version});
            for (int tick = 1; tick <= 3; ++tick) {
                world.step(); world.snapshot(observer);
                const auto next = world.nextPose(observer);
                if (tick < 3) require(!next, "Car-hit corpse exceeded the twenty-Hz pose rate");
                else require(next && next->tick == initial->tick + 3,
                    "Nearby car-hit corpse did not replicate again after fifty milliseconds");
            }
        }
    }
}
void physicsParity(const Options& o) {
    Scene server(o), local(o); openGround(server); openGround(local);
    server.vehicles->add({0, .8f, 0}); local.vehicles->add({0, .8f, 0});
    const auto approach = vehicle_fixture::approach(server,0);
    vehicle_fixture::approach(local,0);
    World world(server); const auto id = world.join();
    viewer::PhysicsScene localScene(local.physics, *local.collision, local.model.boundsMin, local.model.boundsMax);
    // Match World's initial ground residency so both solves use the same mesh sections.
    localScene.prewarmGround(local.spawnEye);
    const auto localStep = [&] {
        local.physics->step(tickSeconds, [&](float seconds) {
            local.vehicles->beforeStep(seconds); viewer::prepareVehicleScene(*local.vehicles, localScene);
        });
    };
    for (int i = 0; i < 120; ++i) { world.step(); localStep(); }
    Command command; command.sequence = vehicle_fixture::walk(world,id,approach)+1; command.contextAction = true;
    for (int i=0;i<74;++i) localStep();
    // Enter immediately submits neutral driving controls on the authority.
    // Match its released brake, rather than only activating parked physics.
    local.vehicles->drive(0,0,0,false);
    world.submit(id, Commands{{command}}); world.step(); localStep();
    require(world.snapshot(id).players[0].vehicle == 0, "Parity fixture must occupy the car");
    command.contextAction = false; command.movement.forward = 1; command.movement.right = .3f;
    local.vehicles->drive(0, 1, .3f, false);
    for (int i = 0; i < 120; ++i) {
        ++command.sequence; world.submit(id, Commands{{command}}); world.step(); localStep();
    }
    std::cout << "vehicle parity position/velocity delta="
              << glm::distance(server.vehicles->pose(0).chassis.center, local.vehicles->pose(0).chassis.center) << ','
              << glm::distance(server.vehicles->velocity(0), local.vehicles->velocity(0)) << '\n';
    require(glm::distance(server.vehicles->pose(0).chassis.center, local.vehicles->pose(0).chassis.center) < .01f &&
            glm::distance(server.vehicles->velocity(0), local.vehicles->velocity(0)) < .01f,
            "Multiplayer must preserve single-player acceleration, directional grip and steering physics");
}
void environmentalActivation(const Options& o) {
    for (const bool blast : {false,true}) {
        Scene server(o), client(o); openGround(server);
        server.vehicles->add({0,.8f,0});
        const float length = server.vehicles->config(0).dimensions.z;
        server.vehicles->add(blast ? glm::vec3(3,.8f,0) : glm::vec3(0,.8f,-length-.25f));
        server.vehicles->add({20,.8f,0});
        World world(server); const auto observer = world.join();
        if (blast) {
            require(server.grenades->throwFrom({0,2.8f,5},{1,0,0},{},0,{.05f,8,.01f}, .45f,*server.collision),
                    "Arm authoritative vehicle blast fixture");
        } else {
            const float mass = server.vehicles->config(0).weightKg;
            server.vehicles->applyImpulse(0,{0,0,-12*mass},server.vehicles->pose(0).chassis.center);
        }
        bool moved = false;
        for (int frame=0;frame<60 && !moved;++frame) {
            world.step();
            moved = glm::length(server.vehicles->velocity(1)) > .5f;
        }
        require(moved && server.vehicles->simulating(1),"Server failed to activate a parked car after impact or detonation");
        require(!server.vehicles->simulating(2),"Server activated a distant parked car");
        if (blast) {
            const auto before = server.vehicles->pose(1).chassis.rotation;
            for (int step=0; step<6; ++step) world.step();
            require(std::abs(glm::dot(before, server.vehicles->pose(1).chassis.rotation)) < .99999f,
                    "An off-center grenade must turn the activated car");
        }
        const auto state = wire(world.snapshot(observer));
        bool replicated = false;
        for (const auto& vehicle : state.vehicles)
            if (vehicle.id == 1) replicated = glm::length(vehicle.velocity) > .5f;
        require(replicated,"Environmentally activated car motion was not replicated");
        Snapshots playback;
        const double now = double(state.tick)/60;
        require(playback.push(state,now),"Activated vehicle snapshot was rejected");
        playback.apply(client,now);
        require(client.vehicles->count() == 3 && client.vehicles->simulatedCars().empty(),
                "Replicating an activated car constructed client suspension physics");
        if (blast)
            require(std::abs(glm::dot(server.vehicles->pose(1).chassis.rotation,
                                      client.vehicles->pose(1).chassis.rotation)) > .99999f,
                    "The client lost the car's blast rotation");
    }
}
}
int main(int argc, char** argv) {
    try {
        require(argc == 3, "Expected test map and scratch directory");
        const auto o = options(argv[1]);
        if (std::string(argv[2]) == "--kei-truck") {
            keiTruck(o);
            std::cout << "Multiplayer kei truck entry, two-seat limit, driving and late-join checks passed\n";
            return 0;
        }
        protocolChecks(); floodedPassenger(o); panelInteractions(o); contextBoarding(o); seatReservations(o);
        movingExit(o,false); movingExit(o,true);
        luggage(o); emergencyExit(o); upperWindow(o);
        acknowledgedUpdates(o); seatedExertion(o); leaningAndFiring(o); seatedGunSelection(o); chaseCameraAim(o); ownershipAndDriving(o); passengerOnly(o); keiTruck(o); passengers(o);
        extrapolation(o); parkedRadioLure(o); zombieImpacts(o); physicsParity(o); environmentalActivation(o); parkedPopulation(o,argv[2]);
        std::cout << "Multiplayer vehicle ownership, physics, late join, timeout, camera and wire checks passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
