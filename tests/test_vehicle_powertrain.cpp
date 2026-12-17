#include "vehicle_powertrain.hpp"
#include "vehicle_layer.hpp"
#include "physics_world.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
constexpr float dt = 1.f / 60;
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
viewer::VehicleConfig load(const char* name) { return viewer::loadVehicleConfig(std::filesystem::path(TEST_VEHICLE_CONFIGS) / name); }
float spinForRpm(const viewer::VehicleConfig& c, int gear, float rpm) {
    return -rpm * glm::two_pi<float>() / (60 * viewer::vehicleGearRatio(c.transmission, gear));
}
void curvesShiftsAndBraking() {
    viewer::VehicleEngineConfig engine;
    engine.torqueCurve = {{1000, 100}, {3000, 200}, {6000, 150}};
    require(viewer::vehicleEngineTorque(engine, 2000) == 150 && viewer::vehicleEngineTorque(engine, 500) == 100 &&
            viewer::vehicleEngineTorque(engine, 7000) == 150, "Engine torque must interpolate RPM samples and clamp curve endpoints");
    viewer::VehicleConfig c; viewer::VehiclePowertrainState state;
    const float spin = spinForRpm(c, 1, c.transmission.upshiftRpm + 100);
    auto output = viewer::advanceVehiclePowertrain(c, state, spin, 1, false, 15, dt);
    require(state.pendingGear == 2 && state.shiftRemaining > .1f && output.wheelTorque == 0,
            "Reaching the upshift threshold must start a shift and cut drive torque");
    int frames = 0;
    while (state.shiftRemaining > 0 && frames++ < 120) {
        output = viewer::advanceVehiclePowertrain(c, state, spin, 1, false, 15, dt);
        if (state.shiftRemaining > 0)
            require(output.wheelTorque == 0 && state.clutch == 0, "Drive must stay disconnected throughout the shift delay");
    }
    require(state.gear == 2 && frames * dt >= c.transmission.shiftSeconds - dt && output.wheelTorque < 0,
            "The new gear must engage after the delay and resume forward torque");
    state.gear = state.pendingGear = 3; state.clutch = 1; state.shiftRemaining = 0;
    output = viewer::advanceVehiclePowertrain(c, state, spinForRpm(c, 3, 3200), 0, false, 15, dt);
    require(output.wheelTorque > 0 && !output.brake, "Throttle release must create engine braking without the service brakes");
    state.gear = state.pendingGear = static_cast<int>(c.transmission.forwardRatios.size());
    output = viewer::advanceVehiclePowertrain(c, state, spinForRpm(c, state.gear, c.engine.redlineRpm + 200), 1, false, 40, dt);
    require(output.wheelTorque == 0 && state.rpm <= c.engine.redlineRpm,
            "Top-gear redline must cut engine drive rather than add an artificial speed cap");
    state = {};
    output = viewer::advanceVehiclePowertrain(c, state, -20, -1, false, 5, dt);
    require(output.brake && output.wheelTorque == 0 && state.gear == 1,
            "Reverse input while travelling forward must brake before selecting reverse");
    for (int i = 0; i < 60; ++i) output = viewer::advanceVehiclePowertrain(c, state, 0, -1, false, 0, dt);
    require(state.gear == -1 && output.wheelTorque > 0 && !output.brake,
            "Reverse must engage and drive backward after stopping and the gear-selection delay");
    output = viewer::advanceVehiclePowertrain(c, state, 0, -1, true, 0, dt);
    require(output.brake && output.wheelTorque == 0 && state.clutch == 0,
            "Service braking must open the automatic clutch");
    const auto slowDrag = viewer::vehicleResistanceForce(c, {0, 0, -10}, 0, dt);
    const auto fastDrag = viewer::vehicleResistanceForce(c, {0, 0, -20}, 0, dt);
    require(slowDrag.z > 0 && std::abs(fastDrag.z / slowDrag.z - 4) < .001f,
            "Aerodynamic drag must oppose motion and grow with squared speed");
    const auto rolling = viewer::vehicleResistanceForce(c, {0, 0, -.0002f}, c.weightKg * 9.8f, dt);
    require(rolling.z > 0 && rolling.z * dt / c.weightKg <= .0002f + 1e-7f,
            "Rolling resistance must not reverse slow motion in a single step");
}
void directionChangeSafety() {
    const viewer::VehicleConfig config;
    for (const int direction : {-1, 1}) {
        viewer::VehiclePowertrainState state;
        state.gear = state.pendingGear = -direction;
        auto output = viewer::advanceVehiclePowertrain(config, state, 0, float(direction), false, 0, dt);
        require(state.shiftRemaining > 0 && output.brake, "Selecting the opposite direction must start with the brakes applied");
        output = viewer::advanceVehiclePowertrain(config, state, 0, float(direction), false, 0, dt);
        require(output.brake && output.wheelTorque == 0,
                "Direction-selection delays must keep the brakes applied so a stopped car cannot roll away");
        // A slope or impact can move the car again before the selection delay expires.
        for (int frame = 0; frame < 90; ++frame) {
            output = viewer::advanceVehiclePowertrain(config, state, float(direction) * 10, float(direction), false,
                                                      float(-direction) * 3, dt);
            require((state.gear < 0 ? -1 : 1) == -direction && output.brake && output.wheelTorque == 0,
                    "An opposite gear must not engage if the car starts moving during the selection delay");
        }
        for (int frame = 0; frame < 90; ++frame)
            output = viewer::advanceVehiclePowertrain(config, state, 0, float(direction), false, 0, dt);
        require((state.gear < 0 ? -1 : 1) == direction && !output.brake && output.wheelTorque * direction < 0,
                "Direction selection must resume and supply torque once the car has stopped again");
    }
}
struct Road {
    std::shared_ptr<viewer::PhysicsWorld> physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars;
    b3BodyId floor{};
    b3MeshData* mesh = nullptr;
    explicit Road(const viewer::VehicleConfig& config, float grade = 0) : cars(physics, {config}) {
        const auto rotation = glm::angleAxis(std::atan(grade), glm::vec3(1, 0, 0));
        const auto center = glm::vec3(0);
        auto body = b3DefaultBodyDef(); body.position = {center.x, center.y, center.z};
        body.rotation = {{rotation.x, rotation.y, rotation.z}, rotation.w};
        floor = b3CreateBody(physics->id(), &body);
        auto shape = b3DefaultShapeDef(); shape.baseMaterial.friction = .6f;
        b3Vec3 vertices[] = {{-1000, 0, 5000}, {1000, 0, 5000}, {1000, 0, -5000}, {-1000, 0, -5000}};
        int32_t indices[] = {0, 1, 2, 0, 2, 3};
        b3MeshDef definition{}; definition.vertices = vertices; definition.vertexCount = 4;
        definition.indices = indices; definition.triangleCount = 2;
        definition.identifyEdges = true;
        mesh = b3CreateMesh(&definition, nullptr, 0);
        require(mesh != nullptr, "Cannot create powertrain road mesh");
        b3CreateMeshShape(floor, &shape, mesh, {1, 1, 1});
        cars.add(rotation * glm::vec3(0, .8f, 0), rotation); cars.setDriven(0, true); tick(120);
        require(cars.groundedWheels(0) == (config.id=="ural_4320" ? 6 : 4),
                "Powertrain road fixture needs all tires supported");
    }
    ~Road() { b3DestroyBody(floor); b3DestroyMesh(mesh); }
    void tick(int frames) {
        for (int i = 0; i < frames; ++i) physics->step(dt, [&](float seconds) { cars.beforeStep(seconds); });
    }
    float speed() const {
        return glm::dot(cars.velocity(0), cars.pose(0).chassis.rotation * glm::vec3(0, 0, -1));
    }
    float accelerate(float target) {
        cars.drive(0, 1, 0, false);
        for (int frame = 1; frame <= 1800; ++frame) {
            tick(1); const auto engine = cars.powertrain(0);
            require(std::isfinite(engine.rpm) && engine.rpm >= cars.config(0).engine.idleRpm - 1 &&
                    engine.rpm <= cars.config(0).engine.redlineRpm + 1, "Engine RPM must remain between idle and redline");
            if (speed() >= target) return frame * dt;
        }
        throw std::runtime_error("Vehicle did not reach its target road speed within thirty seconds");
    }
};
void accelerationAndHills() {
    const auto fiat = load("fiat_126p_maluch_basic.toml"), tuned = load("fiat_126p_maluch_tuned.toml");
    const auto corolla = load("toyota_corolla_1999.toml"), mercedes = load("mercedes_benz_s_500_1995.toml");
    Road small(fiat), modified(tuned), family(corolla), luxury(mercedes);
    const float fiatTime = small.accelerate(50.f / 3.6f), tunedTime = modified.accelerate(50.f / 3.6f);
    const float corollaTime = family.accelerate(50.f / 3.6f), mercedesTime = luxury.accelerate(50.f / 3.6f);
    std::cout << "0-50 km/h seconds: Fiat=" << fiatTime << " tuned=" << tunedTime
              << " Corolla=" << corollaTime << " S500=" << mercedesTime << '\n';
    require(mercedesTime < corollaTime && corollaTime < fiatTime && tunedTime < fiatTime * .85f,
            "Engine/gearing choices must produce distinct acceleration and reward the tuned Fiat's extra torque");
    for (const auto& config : {fiat, corolla, mercedes}) {
        Road hill(config, .1f); const auto start = hill.cars.pose(0).chassis.center;
        hill.cars.drive(0, 1, 0, false); hill.tick(240);
        require(hill.cars.pose(0).chassis.center.z < start.z - 1 && hill.speed() > 1,
                "Automatic launch clutch and first gear must start the vehicle uphill on a ten-percent grade");
    }
}
void catalogLaunchAndTerminalSpeed() {
    for (const auto& config : viewer::loadVehicleConfigs(TEST_VEHICLE_CONFIGS)) {
        Road road(config); road.cars.drive(0, 1, 0, false); road.tick(180);
        require(road.speed() > 2 && road.speed() < 18 &&
                road.cars.groundedWheels(0) == (config.id=="ural_4320" ? 6 : 4),
                "Every catalog engine must launch usefully and keep its tires supported");
    }
    Road small(load("fiat_126p_maluch_basic.toml"));
    small.cars.drive(0, 1, 0, false); small.tick(4800);
    const float speed = small.speed(); small.tick(600);
    std::cout << "Fiat terminal speed=" << speed << '/' << small.speed() << " m/s\n";
    require(speed > 25 && speed < 40 && std::abs(small.speed() - speed) < .8f &&
            small.cars.powertrain(0).gear == 4 && small.cars.powertrain(0).rpm < small.cars.config(0).engine.redlineRpm * .98f,
            "Road resistance must balance the small engine below redline in top gear without a shared speed cap");
}
void coastReverseAndShifts() {
    auto config = load("toyota_corolla_1999.toml");
    auto noBrake = config; noBrake.engine.engineBrakeNm = 0;
    Road engineBraking(config), freeCoast(noBrake);
    engineBraking.accelerate(15); freeCoast.accelerate(15);
    engineBraking.cars.drive(0, 0, 0, false); freeCoast.cars.drive(0, 0, 0, false);
    engineBraking.tick(180); freeCoast.tick(180);
    std::cout << "coast speed with/without engine braking=" << engineBraking.speed() << '/' << freeCoast.speed() << '\n';
    require(engineBraking.speed() > 0 && engineBraking.speed() < freeCoast.speed() - .4f,
            "Engine braking must slow the car more than aerodynamic and rolling resistance alone");
    Road reverse(config); reverse.accelerate(8); reverse.cars.drive(0, -1, 0, false);
    for (int frame = 0; frame < 600; ++frame) {
        reverse.tick(1);
        if (reverse.cars.powertrain(0).gear < 0)
            require(reverse.speed() < .6f, "Reverse gear must never engage while still driving forward at speed");
    }
    const float reverseLimit = config.transmission.reverseMaxRpm * glm::two_pi<float>() * config.tireRadius /
        (60 * viewer::vehicleGearRatio(config.transmission, -1));
    require(reverse.speed() < -2 && -reverse.speed() <= reverseLimit * 1.05f,
            "Reverse must move usefully and settle below its reverse gearing/rev-limit bound");
    Road shifts(config); shifts.cars.drive(0, 1, 0, false);
    int highest = 1, shiftFrames = 0;
    for (int frame = 0; frame < 1200; ++frame) {
        shifts.tick(1); const auto state = shifts.cars.powertrain(0);
        highest = std::max(highest, state.gear);
        if (state.shiftRemaining > 0) { ++shiftFrames; require(state.clutch == 0, "Automatic gear changes must cut clutch drive"); }
    }
    std::cout << "automatic highest gear=" << highest << " shift frames=" << shiftFrames << '\n';
    require(highest >= 3 && shiftFrames >= 30 && shifts.speed() > 20,
            "Sustained acceleration must work through multiple delayed automatic shifts");
}
}
int main() {
    try { curvesShiftsAndBraking(); directionChangeSafety(); accelerationAndHills(); catalogLaunchAndTerminalSpeed(); coastReverseAndShifts(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
