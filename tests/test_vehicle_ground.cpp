#include "vehicle_placement.hpp"
#include "vehicle_player.hpp"
#include "collision_box.hpp"
#include "interior_fixture.hpp"
#include "physics_scene.hpp"
#include <box3d/box3d.h>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
using glm::vec3;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void slopeAndActivation() {
    Model model;
    model.materials.push_back({});
    const auto surface = [](float x, float z) { return vec3(x, 2 + .09f*x - .05f*z, z); };
    interior_fixture::quad(model, surface(-30,-30), surface(-30,30), surface(30,30), surface(30,-30), "terrain");
    interior_fixture::bounds(model);
    auto physics = std::make_shared<PhysicsWorld>();
    CollisionWorld ground(model);
    PhysicsScene scene(physics, ground, model.boundsMin, model.boundsMax);
    VehicleLayer cars(physics);
    ground.setVehicles(&cars);
    const auto yaw = glm::angleAxis(.7f, vec3(0,1,0));
    const auto old = yaw * glm::angleAxis(.08f, vec3(0,0,1));
    const auto pivot = surface(4,-5);
    const auto start = pivot + vec3(0,.27f,0) + old * vec3(0,vehiclePivotHeight,0);
    placeVehicles(cars, {{"slope", start, old}}, ground);
    const auto parked = cars.pose(0);
    const auto normal = glm::normalize(vec3(-.09f,1,.05f));
    const auto forward = parked.chassis.rotation * vec3(0,0,-1);
    require(glm::distance(parked.chassis.center, pivot + vehiclePivotHeight*normal) < .0005f,
            "The original ground pivot must remain over its authored X/Z");
    require(glm::distance(glm::normalize(vec3(forward.x,0,forward.z)), yaw * vec3(0,0,-1)) < .0001f,
            "Refitting tilt changed the parking direction");
    const auto checkWheels = [&](const VehiclePose& pose) {
        for (const auto& wheel : pose.wheels) {
            const auto hub = vec3(wheel[3]);
            require(std::abs(glm::dot(hub - pivot, normal) - cars.config(0).tireRadius) < .0005f,
                    "Tire is not tangent to the banked road");
            require(std::abs(glm::dot(vec3(wheel[1]), normal)) < .0001f, "Wheel axle did not tilt with the chassis");
        }
    };
    checkWheels(parked);
    const auto step = [&] {
        physics->step(1.f/60, [&](float dt) { cars.beforeStep(dt); prepareVehicleScene(cars,scene); });
    };
    const auto revision = cars.poseRevision(0);
    for (int i=0; i<30; ++i) step();
    const auto count = b3World_GetCounters(physics->id());
    require(cars.simulatedCars().empty() && count.bodyCount == 1 && count.jointCount == 0 &&
            cars.poseRevision(0) == revision, "Ground fitting activated a car or streamed terrain physics");
    VehicleAccess driver;
    require(driver.toggleDriving(cars,{0,0}) && cars.simulating(0), "Driving did not activate wheel physics");
    checkWheels(cars.pose(0));
    cars.drive(0,0,0,true);
    for (int i=0; i<45; ++i) {
        step();
        require(std::abs(cars.pose(0).chassis.center.y - parked.chassis.center.y) < .01f,
                "The chassis dropped or bounced on activation");
    }
    require(cars.groundedWheels(0) == 4, "The active car lost tire support");
    require(placeVehicleNear(cars,ground,{0,4,0},model.boundsMin,model.boundsMax),
            "Could not place the nearby fallback car");
    checkWheels(cars.pose(1));
    require(!cars.simulating(1), "Fallback car spawned active");
}

void pad(Model& model, float x, float z, float y, const char* name = "terrain") {
    interior_fixture::quad(model, {x-.25f,y,z-.25f}, {x-.25f,y,z+.25f},
                           {x+.25f,y,z+.25f}, {x+.25f,y,z-.25f}, name);
}
void unevenSupport() {
    // Narrow pads under the tires only. The center and the nominal parking
    // footprint's corners have no ground. Opposite wheels must move together.
    Model model;
    model.materials.push_back({});
    VehicleConfig config;
    config.tireRadius = .29f;
    const std::array<float,4> heights{.04f,-.04f,-.04f,.04f};
    for (std::size_t i=0; i<4; ++i) {
        auto& wheel = config.wheels[i];
        wheel.y = config.tireRadius - vehiclePivotHeight;
        pad(model,wheel.x,wheel.z,heights[i]);
        pad(model,wheel.x,wheel.z,.5f,"building_test_roof");
    }
    interior_fixture::bounds(model);
    CollisionWorld ground(model);
    auto physics = std::make_shared<PhysicsWorld>();
    VehicleLayer cars(physics,{config});
    const VehiclePlacement spot{"twist", {0,.9f,0}, glm::quat(1,0,0,0)};
    placeVehicles(cars,{spot},ground);
    const auto pose = cars.pose(0);
    require(std::abs(pose.chassis.center.y - vehiclePivotHeight) < .0001f, "Uneven ground lifted the whole car");
    for (std::size_t i=0; i<4; ++i) {
        const auto hub = vec3(pose.wheels[i][3]);
        require(std::abs(hub.y - config.tireRadius - heights[i]) < .0001f,
                "Parked wheel missed its pad");
        const auto intersects = [&](float y) {
            std::vector<Contact> hits;
            cars.appendContacts(CollisionBox{{hub.x,y,hub.z},vec3(.004f)},0,hits);
            return !hits.empty();
        };
        require(intersects(heights[i]+.012f) && !intersects(heights[i]-.012f),
                "Static tire collider disagrees with wheel pose");
    }
    cars.setDriven(0,true);
    require(cars.pose(0).wheels[1][3] == pose.wheels[1][3], "Activation discarded parked suspension travel");

    model.draws.erase(model.draws.begin());
    CollisionWorld incomplete(model);
    placeVehicles(cars,{spot},incomplete);
    require(cars.pose(1).chassis.center == spot.center && !cars.simulating(1),
            "Incomplete ground support should preserve the authored pose");
}

void tandem() {
    const auto truck = loadVehicleConfig(std::filesystem::path(TEST_VEHICLE_CONFIGS)/"ural_4320.toml");
    Model model;
    model.materials.push_back({});
    for (const auto& hub : truck.wheels) {
        if (hub.z < 0) pad(model,hub.x,hub.z,0);
        else {
            pad(model,hub.x,hub.z-.7f,-.08f);
            pad(model,hub.x,hub.z+.7f,0);
        }
    }
    interior_fixture::bounds(model);
    CollisionWorld ground(model);
    VehicleLayer cars(std::make_shared<PhysicsWorld>(),{truck});
    placeVehicles(cars,{{"truck", {0,1,0}, glm::quat(1,0,0,0)}},ground);
    for (const auto& wheel : cars.pose(0).wheels)
        require(std::abs(wheel[3].y - truck.tireRadius) < .0005f,
                "The rear carriers must use the higher tire contact on each side");
}
}

int main() {
    try { slopeAndActivation(); unevenSupport(); tandem(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
