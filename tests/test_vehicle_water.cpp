#include "vehicle_player.hpp"
#include "physics_world.hpp"
#include "physics_scene.hpp"
#include "interior_fixture.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Model basin(float depth, bool stream, bool blocked) {
    Model model;
    model.materials.push_back({});
    interior_fixture::quad(model, {-80,0,-80},{-80,0,80},{80,0,80},{80,0,-80}, "terrain");
    interior_fixture::quad(model, {-70,depth,-70},{-70,depth,70},{70,depth,70},{70,depth,-70}, "water_surface_test");
    if (stream) for (auto& vertex : model.primitives.back().vertices) {
        vertex.uv.x = 1;
        vertex.color.a = 0;
    }
    if (blocked) for (float x : {-1.3f,1.3f})
        interior_fixture::quad(model, {x,0,-4},{x,0,4},{x,8,4},{x,8,-4},"building_test_walls",glm::mat4(1),true);
    interior_fixture::bounds(model);
    model.boundsMin.y = std::min(model.boundsMin.y,-2.f);
    model.boundsMax.y = 10;
    return model;
}
struct Basin {
    Model model;
    std::shared_ptr<PhysicsWorld> physics = std::make_shared<PhysicsWorld>();
    CollisionWorld world;
    PhysicsScene scene;
    VehicleLayer cars;
    Basin(float depth, float pivot, bool stream = false, bool blocked = false,
          const char* name = "toyota_corolla_1999.toml") :
        model(basin(depth,stream,blocked)), world(model), scene(physics,world,model.boundsMin,model.boundsMax),
        cars(physics,{loadVehicleConfig(std::filesystem::path(TEST_VEHICLE_CONFIGS)/name)}) {
        world.setVehicles(&cars);
        cars.add({0,pivot,0});
    }
    void tick(int frames) {
        for (int i = 0; i < frames; ++i) physics->step(1.f/60,[&](float dt) {
            cars.beforeStep(dt,&world.water());
            prepareVehicleScene(cars,scene);
        });
    }
};
void shallows() {
    Basin bridge(-2,.68f);
    bridge.tick(1);
    require(!bridge.cars.simulating(0), "Water below a crossing woke a parked car");
    Basin dry(-2,.68f), wet(.18f,.68f);
    dry.cars.setDriven(0,true);
    wet.cars.setDriven(0,true);
    dry.tick(90);
    wet.tick(90);
    require(dry.cars.groundedWheels(0)==4 && wet.cars.groundedWheels(0)==4,"Shallow crossing lost wheel support");
    require(wet.cars.wheelTraction(0)[0].friction < dry.cars.wheelTraction(0)[0].friction,
            "Wet tires retained dry grip");
    dry.cars.drive(0,1,0,false);
    wet.cars.drive(0,1,0,false);
    dry.tick(150);
    wet.tick(150);
    require(wet.cars.velocity(0).z < -2 && wet.cars.velocity(0).z > dry.cars.velocity(0).z,
            "Shallow water must slow a moving car without stalling it");
    require(!wet.cars.pose(0).water.stalled && wet.cars.pose(0).water.fill==0,"Shallows flooded the car");
}

void floatAndSink() {
    Basin lake(5,5,true);
    auto& cars = lake.cars;
    cars.setDriven(0,true);
    cars.drive(0,1,0,false);
    lake.tick(15);
    require(!cars.pose(0).water.stalled,"Intake stalled on a short splash");
    lake.tick(165);
    const auto pose = cars.pose(0);
    require(pose.water.stalled && cars.powertrain(0).rpm == 0,"Submerged intake still producing power");
    require(pose.chassis.center.x > .2f && cars.groundedWheels(0) == 0,"Floating car failed to drift away");
    require(!vehicleMouthSubmerged(cars,0,vehicleSeat(cars,0,0)),"Cabin flooded immediately");
    cars.setDriven(0,false);
    int sunk = 0;
    for (int second = 4; second <= 60; ++second) {
        lake.tick(60);
        const auto p = cars.pose(0);
        require(std::isfinite(p.chassis.center.y), "Nonfinite position during sinking");
        if (!sunk && p.chassis.center.y < 4) sunk = second;
    }
    std::cout << "Intact sedan submerged after " << sunk << " seconds\n";
    require(sunk>=20 && sunk<=40,"Intact sedan lost buoyancy outside its expected float interval");
    require(cars.pose(0).water.fill == 1 && cars.pose(0).chassis.center.y < 1.8f &&
            vehicleMouthSubmerged(cars,0,vehicleSeat(cars,0,0)), "Abandoned car failed to flood and settle on the bed");

    Basin damaged(5,5);
    auto crushed = damaged.cars.pose(0);
    crushed.damage.bits = 3 << (2*VehicleDamage::LeftFrontDoor);
    damaged.cars.setPose(0,crushed,{});
    damaged.tick(60*12);
    require(damaged.cars.pose(0).chassis.center.y < 4, "Crushed door did not accelerate flooding");
    Basin truck(5,5,false,false,"ural_4320.toml");
    truck.tick(60*6);
    require(truck.cars.pose(0).chassis.center.y < 2, "Open cargo deck displaced a sealed truck volume");
}

void escape() {
    Basin lake(5,2);
    auto& cars = lake.cars;
    FPSController player;
    auto initial = player.movementState();
    initial.water.breath = 3;
    player.restoreMovement(initial);
    auto pose = cars.pose(0);
    pose.water = {1,true};
    cars.setPose(0,pose,{2,-1,.3f});
    player.restSeated(.5f,vehicleMouthSubmerged(cars,0,vehicleSeat(cars,0,0)));
    const auto exit = vehicleExitState(cars,0,0,lake.world,player);
    require(exit && exit->water.swimming && exit->feet.y > 1 && !exit->grounded,"Escape snapped to the bed");
    require(exit->water.breath == player.water().breath && exit->water.breath < 2.6f &&
            exit->horizontalVelocity.x == 2 && exit->verticalVelocity == -1, "Escape reset breath or momentum");
    player.restoreMovement(*exit);
    player.update(.1f,{},lake.world);
    require(player.water().swimming && player.water().breath < exit->water.breath,"Escape did not continue swimming");
    Basin blocked(5,2,false,true);
    require(!vehicleExitState(blocked.cars,0,0,blocked.world,player),"Escaped through solid walls");
}
void rolledCabin() {
    Basin lake(5,.8f);
    auto& cars = lake.cars;
    auto pose = cars.pose(0);
    pose.water = {.65f,true};
    pose.chassis.rotation = glm::angleAxis(.45f, glm::vec3(0,0,1));
    cars.setPose(0,pose,{});
    require(vehicleMouthSubmerged(cars,0,vehicleSeat(cars,0,0)) &&
            !vehicleMouthSubmerged(cars,0,vehicleSeat(cars,0,1)), "Cabin surface rolled with the car");
    pose.chassis.rotation = glm::angleAxis(glm::half_pi<float>(),glm::vec3(0,0,1));
    pose.water.fill = 1;
    cars.setPose(0,pose,{});
    CameraRig rig(lake.world,lake.model.boundsMin,lake.model.boundsMax,1.5f);
    VehiclePlayer driver;
    driver.followCar(0,cars,rig.camera());
    rig.restSeated(1,true);
    const auto breath = rig.player().water().breath;
    FPSInput escape;
    escape.crouch = escape.jump = true;
    require(driver.move(1.f/60,escape,cars,rig,lake.world) && !driver.occupied() && rig.walking() &&
            rig.player().water().swimming && rig.player().water().breath == breath && rig.player().feet().y > 1.5f,
            "Car resting on its side blocked escape through the upper opening");

    // The drift must not block an intentional swim toward the upper opening.
    cars.setPose(0,pose,{2,0,0});
    VehicleAccess access;
    VehicleSeatRef bottom{0,0};
    FPSInput up;
    up.forward=1;
    up.pitchDegrees=76;
    FPSController occupant;
    for (int i=0;i<10;++i)
        require(!access.update(1.f/60,cars,bottom,lake.world,occupant,up),"Brief movement bailed out of a drifting car");
    std::optional<FPSState> swim;
    for (int i=0;i<10 && !swim;++i) swim=access.update(1.f/60,cars,bottom,lake.world,occupant,up);
    require(swim && swim->water.swimming && swim->feet.y>1.5f && swim->horizontalVelocity.x==2,
            "Looking up and moving forward did not swim out of a drifting rollover");
}

void recovery() {
    Basin road(-2,.68f);
    auto& cars = road.cars;
    cars.setDriven(0,true);
    auto pose = cars.pose(0);
    pose.water = {.2f,true};
    cars.setPose(0,pose,{});
    cars.drive(0,1,0,false);
    road.tick(420);
    require(cars.pose(0).water.fill == 0 && cars.pose(0).water.stalled,"Engine recovered under throttle");
    cars.drive(0,0,0,false);
    road.tick(310);
    require(!cars.pose(0).water.stalled && cars.powertrain(0).rpm>0,"Dry engine did not restart");
}
}
int main() try {
    shallows();
    floatAndSink();
    escape();
    rolledCabin();
    recovery();
    std::cout << "Vehicle water tests passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
