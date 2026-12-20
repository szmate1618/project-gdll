#include "vehicle_player.hpp"
#include "physics_world.hpp"
#include "physics_scene.hpp"
#include "vehicle_steering.hpp"
#include "interior_fixture.hpp"
#include <glm/gtc/constants.hpp>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F run) {
    bool rejected = false;
    try { run(); } catch (const std::exception&) { rejected = true; }
    require(rejected, "Invalid vehicle config was accepted");
}
void powertrainDefinitions(const std::string& valid, const std::filesystem::path& path) {
    auto legacy = valid;
    const auto start = legacy.find("[engine]"), end = legacy.find("[suspension]", start);
    require(start != std::string::npos && end != std::string::npos, "Missing engine fixture");
    legacy.erase(start, end - start);
    const auto read = [&](const std::string& text) {
        { std::ofstream file(path); file << text; }
        return viewer::loadVehicleConfig(path);
    };
    const viewer::VehicleConfig defaults;
    const auto old = read(legacy);
    require(old.engine.redlineRpm == defaults.engine.redlineRpm &&
            old.transmission.forwardRatios == defaults.transmission.forwardRatios &&
            old.dragAreaM2 == defaults.dragAreaM2 && old.serviceBrakeTorqueNm == 1400 && !old.chassisHalfHeight &&
            old.wheelMassKg == 25,
            "Old definitions must receive complete road-car powertrain and brake defaults");
    auto partial = legacy;
    partial.insert(partial.find("[suspension]"), "[engine]\nengine_brake_nm = 42\n\n");
    const auto custom = read(partial);
    require(custom.engine.engineBrakeNm == 42 && custom.engine.idleRpm == defaults.engine.idleRpm,
            "Partial engine tables must override only supplied settings");
    auto diesel = legacy;
    diesel.insert(diesel.find("[suspension]"), R"([engine]
idle_rpm = 600.0
redline_rpm = 2600.0
launch_rpm = 1100.0
engine_brake_nm = 500.0
torque_curve = [[600.0, 400.0], [1500.0, 640.0], [2600.0, 500.0]]

[transmission]
forward_ratios = [7.82, 4.03, 2.50, 1.53, 1.0]
reverse_ratio = 8.0
final_drive = 7.32
upshift_rpm = 2300.0
downshift_rpm = 1100.0
reverse_max_rpm = 1800.0

[resistance]
drag_area_m2 = 4.5

[brakes]
torque_nm = 6500.0

[chassis]
half_height_m = 0.28

)");
    diesel.insert(diesel.find("[wheels]") + std::string("[wheels]").size(), "\nmass_kg = 150.0");
    const auto truck = read(diesel);
    require(truck.engine.redlineRpm == 2600 && truck.engine.engineBrakeNm == 500 &&
            truck.transmission.forwardRatios.front() == 7.82f && truck.transmission.reverseRatio == 8 &&
            truck.transmission.finalDrive == 7.32f && truck.dragAreaM2 == 4.5f && truck.serviceBrakeTorqueNm == 6500 &&
            truck.chassisHalfHeight && *truck.chassisHalfHeight == .28f && truck.wheelMassKg == 150,
            "Heavy diesel powertrain and brake settings must load without road-car limits");
    for (const std::string mass : {"0", "-1", "300", "nan", "inf", "true"}) {
        auto invalid = legacy;
        invalid.insert(invalid.find("[wheels]") + std::string("[wheels]").size(), "\nmass_kg = " + mass);
        rejects([&] { read(invalid); });
    }
    for (const std::string body : {
        "[engine]\ntorque_curve = []", "[engine]\ntorque_curve = [[850, 40], [850, 90], [6500, 50]]",
        "[engine]\ntorque_curve = [[850, 40], [5000, 90]]", "[engine]\ntorque_curve = [[850, 0], [6500, 0]]",
        "[engine]\ntorque_curve = [[850, 40], [6500, -1]]", "[engine]\ntorque_curve = [[850, 40], [6500]]",
        "[engine]\ntorque_curve = [[850, 40], [6500, true]]", "[engine]\nlaunch_rpm = 9000",
        "[engine]\nidle_rpm = nan", "[engine]\nredline_rpm = 1999",
        "[engine]\nengine_brake_nm = 1001", "[engine]\nengine_brake_nm = nan",
        "[transmission]\nforward_ratios = []",
        "[transmission]\nforward_ratios = [3.5, 4.0]", "[transmission]\nforward_ratios = [3.5, 0]",
        "[transmission]\nforward_ratios = [10.1, 4.0]", "[transmission]\nforward_ratios = [8.0, 8.0]",
        "[transmission]\nreverse_ratio = 10.1", "[transmission]\nreverse_ratio = inf",
        "[transmission]\nfinal_drive = 12.1", "[transmission]\nfinal_drive = nan",
        "[transmission]\nforward_ratios = [true]", "[transmission]\nshift_seconds = 0",
        "[transmission]\nreverse_max_rpm = 7000", "[transmission]\ndownshift_rpm = 6000",
        "[resistance]\ndrag_area_m2 = inf", "[resistance]\ndrag_area_m2 = 10.1",
        "[resistance]\nrolling_coefficient = -0.1",
        "[brakes]\ntorque_nm = 0", "[brakes]\ntorque_nm = -1", "[brakes]\ntorque_nm = 20001",
        "[brakes]\ntorque_nm = nan", "[brakes]\ntorque_nm = inf", "[brakes]\ntorque_nm = true",
        "[chassis]\nhalf_height_m = 0", "[chassis]\nhalf_height_m = -1", "[chassis]\nhalf_height_m = 1",
        "[chassis]\nhalf_height_m = inf", "[chassis]\nhalf_height_m = nan", "[chassis]\nhalf_height_m = false",
        "engine = 1", "transmission = []", "resistance = false", "brakes = 1", "chassis = []"}) {
        auto text = legacy;
        // Root scalar/table-type errors must precede the first TOML section.
        text.insert(body.front() == '[' ? text.find("[suspension]") : 0, body + "\n\n");
        rejects([&] { read(text); });
    }
}
bool cabDoor(viewer::VehicleLayer& cars, viewer::CameraRig& rig, const viewer::CollisionWorld& world,
             viewer::VehiclePlayer& player, unsigned seat) {
    const bool leaving=player.occupied();
    if (player.driving()) player.toggleDriving(cars);
    const auto part=viewer::VehiclePart(seat);
    cars.movePanel(0,part,255);
    const auto outward=cars.pose(0).chassis.rotation*glm::vec3(seat?1:-1,0,0);
    const auto direction=leaving?outward:-outward;
    viewer::FPSInput input;
    input.yawDegrees=glm::degrees(std::atan2(direction.z,direction.x));
    rig.camera().setOrientation(input.yawDegrees,0);
    for (int i=0;i<110;++i) {
        input.forward=i>0?1:0;
        player.move(1.f/60,input,cars,rig,world);
        if (player.occupied()!=leaving && !player.climbing()) {
            cars.movePanel(0,part,0);
            return leaving || (player.seat()==seat && (seat!=0 || player.toggleDriving(cars)));
        }
        if (rig.walking()) rig.update(1.f/60,input.forward,0,0,false,false);
    }
    return false;
}
void truckEntryAndDriving(const viewer::VehicleConfig& config) {
    require(config.seats.size() == 2 && config.cabin.has_value(), "Truck needs exactly two cab seats");
    require(config.bodyWidth && std::abs(*config.bodyWidth - 1.395f) < .0001f &&
            std::abs(config.dimensions.y - 1.715f) < .0001f &&
            std::abs(config.wheels[2].z - config.wheels[0].z - 1.9f) < .0001f &&
            std::abs(config.wheels[1].x - config.wheels[0].x - 1.205f) < .0001f &&
            std::abs(config.wheels[3].x - config.wheels[2].x - 1.215f) < .0001f,
            "Truck dimensions, wheelbase and tracks must match the Acty reference");
    auto invalid = config; invalid.cabin->halfExtents.y = -1;
    rejects([&] { viewer::validateVehicleConfig(invalid); });
    invalid = config; invalid.cabin->center.z = 2;
    rejects([&] { viewer::validateVehicleConfig(invalid); });
    viewer::Model terrain; terrain.materials.push_back({});
    interior_fixture::quad(terrain, {-80,0,-80}, {-80,0,80}, {80,0,80}, {80,0,-80}, "terrain");
    interior_fixture::bounds(terrain); terrain.boundsMax.y = 8;
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics,{config}); cars.add({0,viewer::vehiclePivotHeight,0});
    std::vector<viewer::Contact> bodyContacts;
    cars.appendContacts({.74f,.35f,0}, .01f, .1f, 0, bodyContacts);
    require(std::abs(cars.pose(0).chassis.halfExtents.x - .6975f) < .0001f &&
            bodyContacts.empty(),
            "Truck chassis collision must exclude the mirrors' full visual span");
    viewer::CollisionWorld world(terrain); world.setVehicles(&cars);
    viewer::PhysicsScene scene(physics,world,terrain.boundsMin,terrain.boundsMax);
    // The front cab blocks walking, while the open bed has no phantom sedan roof.
    require(cars.overlaps({-.1f,1.1f,-1.1f},{.1f,1.3f,-.9f}), "Truck front cab has no parked collision");
    // Query actual contacts: broad-phase padding above the lower body can
    // overlap this open space without there being a solid cabin behind it.
    std::vector<viewer::Contact> bedContacts;
    cars.appendContacts({0,1.2f,.9f}, .1f, .15f, 0, bedContacts);
    require(bedContacts.empty(), "Truck bed retained a sedan cabin collider");
    require(!viewer::vehicleEntry(cars,{1.4f,1.7f,1.2f},world), "Cargo bed exposed a rear door entry");
    viewer::CameraRig driverRig(world,terrain.boundsMin,terrain.boundsMax,1.5f);
    viewer::CameraRig passengerRig(world,terrain.boundsMin,terrain.boundsMax,1.5f);
    require(driverRig.enterWalking(glm::vec3(-1.4f,1.7f,-.88f)) && passengerRig.enterWalking(glm::vec3(1.4f,1.7f,-.88f)),
            "Truck occupants could not stand beside the two doors");
    viewer::VehiclePlayer driver, passenger;
    require(cabDoor(cars,passengerRig,world,passenger,1) && passenger.seat()==1 && !cars.simulating(0),
            "Truck passenger must enter without enabling suspension");
    require(cabDoor(cars,driverRig,world,driver,0) && driver.driving(), "Truck driver door did not enable driving");
    const auto tick = [&](int frames) {
        for (int i=0;i<frames;++i) physics->step(1.f/60,[&](float seconds) {
            viewer::prepareVehicleScene(cars,scene); cars.beforeStep(seconds);
        });
    };
    tick(120);
    const auto start = cars.pose(0).chassis.center;
    cars.drive(0,1,0,false); tick(120);
    require(cars.pose(0).chassis.center.z < start.z-4 && -cars.velocity(0).z > 3,
            "Truck failed to drive forward on its configured tires and mass");
    cars.drive(0,0,0,true); tick(240);
    require(glm::length(cars.velocity(0)) < .3f, "Truck could not brake for exit");
    require(cabDoor(cars,passengerRig,world,passenger,1) && !passenger.occupied(), "Truck passenger could not exit");
    require(cabDoor(cars,driverRig,world,driver,0) && !driver.occupied(), "Truck driver could not exit");
}
void militaryTruckEntryAndDriving(const viewer::VehicleConfig& config) {
    require(config.seats.size() == 2 && config.cabin && config.weightKg > 6000,
            "Military truck needs a heavy chassis and two cab seats");
    viewer::Model terrain; terrain.materials.push_back({});
    interior_fixture::quad(terrain, {-200,0,-200}, {-200,0,200}, {200,0,200}, {200,0,-200}, "terrain");
    interior_fixture::bounds(terrain); terrain.boundsMax.y = 8;
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars(physics,{config}); cars.add({0,viewer::vehiclePivotHeight,0});
    viewer::CollisionWorld world(terrain); world.setVehicles(&cars);
    viewer::PhysicsScene scene(physics,world,terrain.boundsMin,terrain.boundsMax);
    viewer::CameraRig driverRig(world,terrain.boundsMin,terrain.boundsMax,1.5f);
    viewer::CameraRig passengerRig(world,terrain.boundsMin,terrain.boundsMax,1.5f);
    const auto standBeside = [&](viewer::CameraRig& rig, std::size_t seat) {
        auto eye = cars.pose(0).chassis.center + config.seats[seat].exitPosition;
        eye.y = rig.player().config().eyeHeight + .005f;
        return rig.enterWalking(eye);
    };
    require(standBeside(driverRig,0) && standBeside(passengerRig,1),
            "Military truck occupants could not stand beside the cab doors");
    viewer::VehiclePlayer driver, passenger;
    require(cabDoor(cars,passengerRig,world,passenger,1) && passenger.seat() == 1 && !cars.simulating(0),
            "Military truck passenger entry must preserve parked physics");
    require(cabDoor(cars,driverRig,world,driver,0) && driver.driving(),
            "Military truck driver entry must enable driving");
    require(config.chassisHalfHeight && cars.pose(0).chassis.halfExtents.y == *config.chassisHalfHeight,
            "Military truck active collider must use the configured chassis height");
    const auto tick = [&](int frames) {
        for (int i=0;i<frames;++i) physics->step(1.f/60,[&](float seconds) {
            viewer::prepareVehicleScene(cars,scene); cars.beforeStep(seconds);
        });
    };
    tick(120);
    cars.drive(0,0,1,false); tick(90);
    const auto steered = cars.pose(0);
    const auto targets = viewer::vehicleFrontSteeringAngles(config,viewer::vehicleSteeringTarget(1));
    for (std::size_t wheel = 0; wheel < targets.size(); ++wheel) {
        const auto axle = glm::conjugate(steered.chassis.rotation) * glm::vec3(steered.wheels[wheel][1]);
        const float angle = std::atan2(axle.z,axle.x);
        require(std::abs(angle + targets[wheel]) < .15f,
                "Military truck front tires cannot reach useful loaded steering lock");
    }
    require(cars.groundedWheels(0) == 6 && glm::length(cars.velocity(0)) < .3f,
            "Military truck stationary steering must retain supported, stationary tires");
    cars.drive(0,0,0,false); tick(90);
    const auto start = cars.pose(0).chassis.center;
    cars.drive(0,1,0,false);
    for (int frame = 0; frame < 600 && -cars.velocity(0).z < 8; ++frame) tick(1);
    const float roadSpeed = -cars.velocity(0).z;
    require(roadSpeed >= 8 && cars.pose(0).chassis.center.z < start.z - 12,
            "Military truck diesel drivetrain failed to reach a useful road speed");
    const auto brakeStart = cars.pose(0).chassis.center;
    cars.drive(0,0,0,true); tick(240);
    require(glm::length(cars.velocity(0)) < .3f &&
            glm::distance(cars.pose(0).chassis.center,brakeStart) < 12 && cars.groundedWheels(0) == 6,
            "Military truck must stop from 8 m/s using its configured heavy-vehicle brakes");
    std::cout << "Military truck road speed=" << roadSpeed
              << " braking distance=" << glm::distance(cars.pose(0).chassis.center,brakeStart) << '\n';
    require(cabDoor(cars,passengerRig,world,passenger,1) && !passenger.occupied(),
            "Military truck passenger could not exit after driving");
    require(cabDoor(cars,driverRig,world,driver,0) && !driver.occupied(),
            "Military truck driver could not exit after braking");
}
}
int main(int argc, char** argv) {
    try {
        require(argc == 2, "Fixture directory missing");
        const auto types = viewer::loadVehicleConfigs(TEST_VEHICLE_CONFIGS);
        require(types.size() == 18 && types[0].id == "toyota_corolla_1999", "Missing car types or unstable default");
        truckEntryAndDriving(viewer::loadVehicleConfig(std::filesystem::path(TEST_VEHICLE_CONFIGS) / "japanese_kei_truck_1990s.toml"));
        militaryTruckEntryAndDriving(viewer::loadVehicleConfig(std::filesystem::path(TEST_VEHICLE_CONFIGS) / "ural_4320.toml"));
        for (const auto& c : types) require(c.seats.size() <= 4 && c.seats.size() >= 1 && !c.name.empty(), "Invalid car seats/name");
        std::filesystem::create_directories(argv[1]);
        const auto path = std::filesystem::path(argv[1]) / "car.toml";
        std::ifstream source(std::filesystem::path(TEST_VEHICLE_CONFIGS) / "toyota_corolla_1999.toml");
        const std::string valid((std::istreambuf_iterator<char>(source)), {});
        require(!valid.empty(), "Missing config fixture");
        powertrainDefinitions(valid, path);
        const auto write = [&](const std::string& text) { std::ofstream file(path); file << text; };
        auto water = valid;
        const auto waterStart = water.find("[water]");
        require(waterStart != std::string::npos, "Missing water fixture");
        water.erase(waterStart, water.find("[dimensions]",waterStart) - waterStart);
        write(water);
        const auto defaults = viewer::loadVehicleConfig(path).water;
        require(!defaults.intake && defaults.airVolumeM3 == 0, "Legacy car lost automatic water settings");
        write(water + "\n[water]\nfill_seconds = 17\ndrain_seconds = 30\ndamage_leak = 0.5\n");
        const auto rates = viewer::loadVehicleConfig(path).water;
        require(rates.fillSeconds == 17 && rates.drainSeconds == 30 && rates.damageLeak == .5f,
                "Vehicle water rates were ignored");
        for (const std::string field : {"fill_seconds = 0", "drain_seconds = nan", "air_volume_m3 = -2",
                                        "front_fraction = 1", "damage_leak = -1", "intake = [0,5,0]"}) {
            write(water + "\n[water]\n" + field);
            rejects([&] { viewer::loadVehicleConfig(path); });
        }
        auto oldDrive = valid;
        const auto driveStart = oldDrive.find("[drivetrain]");
        const auto driveEnd = oldDrive.find("[suspension]", driveStart);
        require(driveStart != std::string::npos && driveEnd != std::string::npos, "Missing drivetrain fixture");
        oldDrive.erase(driveStart, driveEnd - driveStart);
        write(oldDrive);
        require(viewer::loadVehicleConfig(path).driveLayout == viewer::VehicleDriveLayout::All,
                "Definitions without drivetrain settings must preserve the all-wheel-drive default");
        const std::string layoutField = "layout = \"fwd\"";
        for (const std::string bad : {"\"unknown\"", "1", "true", "[]"}) {
            auto text = valid;
            const auto layout = text.find(layoutField);
            require(layout != std::string::npos, "Corolla needs the selected FWD layout");
            text.replace(layout, layoutField.size(), "layout = " + bad);
            write(text); rejects([&] { viewer::loadVehicleConfig(path); });
        }
        require(types[0].driveLayout == viewer::VehicleDriveLayout::Front, "Corolla must use front-wheel drive");
        std::array<std::size_t, 3> driveCounts{};
        for (const auto& type : types) ++driveCounts[static_cast<std::size_t>(type.driveLayout)];
        require(driveCounts == std::array<std::size_t, 3>{10, 5, 3},
                "The catalog must explicitly select ten front-drive, five rear-drive and three all-wheel-drive variants");
        auto invalidDrive = types[0]; invalidDrive.driveLayout = static_cast<viewer::VehicleDriveLayout>(99);
        rejects([&] { viewer::validateVehicleConfig(invalidDrive); });
        auto legacy = valid;
        const auto suspensionStart = legacy.find("[suspension]");
        const auto suspensionEnd = legacy.find("[headlights]", suspensionStart);
        require(suspensionStart != std::string::npos && suspensionEnd != std::string::npos, "Missing suspension fixture");
        legacy.erase(suspensionStart, suspensionEnd - suspensionStart);
        write(legacy);
        const auto legacyConfig = viewer::loadVehicleConfig(path);
        require(legacyConfig.suspension.frontFrequencyHz > 0 && legacyConfig.suspension.compressionTravel > 0,
                "Definitions without suspension settings must retain road-car defaults");
        auto partial = legacy;
        partial.insert(partial.find("[headlights]"), "[suspension]\nfront_frequency_hz = 2.25\n\n");
        write(partial);
        const auto partialConfig = viewer::loadVehicleConfig(path);
        require(partialConfig.suspension.frontFrequencyHz == 2.25f &&
                partialConfig.suspension.rearFrequencyHz == legacyConfig.suspension.rearFrequencyHz,
                "Partial suspension settings must override only the specified fields");
        for (const std::string field : {"front_frequency_hz", "rear_frequency_hz", "front_damping_ratio",
                 "rear_damping_ratio", "compression_travel_m", "droop_travel_m", "center_of_mass_height_m", "front_weight_fraction"}) {
            for (const std::string value : {"nan", "inf", "0", "-1", "100", "\"invalid\""}) {
                auto text = legacy;
                text.insert(text.find("[headlights]"), "[suspension]\n" + field + " = " + value + "\n\n");
                write(text); rejects([&] { viewer::loadVehicleConfig(path); });
            }
        }
        for (const auto& change : {std::pair<std::string,std::string>{"seat_count = 4","seat_count = 5"},
                 {"seat_count = 4","seat_count = 3"}, {"entry_radius = 2.0","entry_radius = -1.0"},
                 {"weight_kg = 1100.0","weight_kg = nan"}, {"length_m = 4.1000","length_m = -4.1000"},
                 {"radius_m = ","radius_m = nan # "}}) {
            auto text = valid;
            const auto pos = text.find(change.first);
            require(pos != std::string::npos, "Expected field missing from config fixture");
            text.replace(pos,change.first.size(),change.second);
            { std::ofstream file(path); file << text; }
            rejects([&] { viewer::loadVehicleConfig(path); });
        }
        auto invalid = types[0]; invalid.seats[0].eyePosition.x = 1;
        rejects([&] { viewer::validateVehicleConfig(invalid); });
        for (const float width : {-1.f, 0.f, types[0].dimensions.x + .1f, std::numeric_limits<float>::infinity()}) {
            invalid = types[0]; invalid.bodyWidth = width;
            rejects([&] { viewer::validateVehicleConfig(invalid); });
        }
        invalid = types[0]; invalid.dimensions.y = std::numeric_limits<float>::infinity();
        rejects([&] { viewer::validateVehicleConfig(invalid); });
        require(types[0].dimensions.z == 4.1f, "Corolla did not load its real length");
        for (const auto& c : types) {
            for (const auto& seat : c.seats)
                require(seat.eyePosition.y + viewer::vehiclePivotHeight < c.dimensions.y,
                        "Seated eyes are above the fitted roof");
            for (const auto wheel : c.wheels)
                require(std::abs(wheel.y-c.tireRadius+viewer::vehiclePivotHeight)<.0001f,
                        "Configured tires do not share the placement ground plane");
        }
        auto custom = types[0]; custom.weightKg = 2100;
        custom.seats[0].entryRadius = .25f;
        custom.wheels[0] = {-.95f,-.3f,-1.4f};
        custom.seats[1].eyePosition = {.5f,.85f,-.4f};
        auto physics = std::make_shared<viewer::PhysicsWorld>();
        viewer::VehicleLayer cars(physics,{custom});
        const glm::vec3 center(4,2,7);
        cars.add(center,glm::half_pi<float>());
        const auto pose = cars.pose(0);
        require(glm::distance(glm::vec3(pose.wheels[0][3]),center+pose.chassis.rotation*custom.wheels[0])<1e-5f,
                "Wheel position ignored config or applied node rotation twice");
        require(glm::distance(viewer::vehicleSeat(cars,0,1),center+pose.chassis.rotation*custom.seats[1].eyePosition)<1e-5f,
                "Passenger eye ignored config or vehicle rotation");
        cars.applyImpulse(0,{2000,0,0},center);
        require(std::abs(cars.velocity(0).x-1)<1e-4f,"Configured chassis mass did not affect rigid-body momentum");
        viewer::Model terrain; terrain.materials.push_back({});
        interior_fixture::quad(terrain, {-40,0,-40}, {-40,0,40}, {40,0,40}, {40,0,-40}, "terrain");
        interior_fixture::bounds(terrain);
        viewer::CollisionWorld clear(terrain);
        const auto door = center + pose.chassis.rotation * custom.seats[0].entryPosition;
        const auto onlyDriver = [](std::size_t, std::size_t seat) { return seat == 0; };
        const auto nearby = viewer::vehicleEntry(cars,door+glm::vec3(.24f,0,0),clear,onlyDriver);
        require(nearby && nearby->seat == 0, "Configured entry radius rejected an eye inside its boundary");
        require(!viewer::vehicleEntry(cars,door+glm::vec3(.26f,0,0),clear,onlyDriver),
                "Configured entry radius allowed an eye beyond its boundary");
        require(!viewer::vehicleEntry(cars,door,clear,[](std::size_t,std::size_t) { return false; }),
                "Entry action ignored a fully occupied car");
        const float wallX=door.x+.1f;
        interior_fixture::quad(terrain,{wallX,door.y-1,door.z-1},{wallX,door.y-1,door.z+1},
            {wallX,door.y+1,door.z+1},{wallX,door.y+1,door.z-1},"building_entry_wall",glm::mat4(1),true);
        interior_fixture::bounds(terrain);
        viewer::CollisionWorld blocked(terrain);
        require(!viewer::vehicleEntry(cars,door+glm::vec3(.24f,0,0),blocked,onlyDriver),
                "Vehicle entry action reached through a wall");
        custom.weightKg = 3000;
        require(cars.config(0).weightKg == 2100,"Vehicle definitions were not captured for the running session");
        // Small and large imported types must use their own colliders and tire
        // cylinders, including after changing from parked to driven physics.
        auto fleetWorld = std::make_shared<viewer::PhysicsWorld>();
        viewer::CollisionWorld fleetCollision(terrain);
        viewer::PhysicsScene fleetScene(fleetWorld,fleetCollision,terrain.boundsMin,terrain.boundsMax);
        viewer::VehicleLayer fleet(fleetWorld,types);
        for (std::size_t i=0;i<types.size();++i) {
            const auto center = glm::vec3(float(i%4)*8-12,viewer::vehiclePivotHeight,float(i/4)*8-12);
            fleet.add(center,0,i);
            const auto halfLength = types[i].dimensions.z/2;
            require(fleet.overlaps(center+glm::vec3(-.05f,0,halfLength-.02f),center+glm::vec3(.05f,1,halfLength+.02f)),
                    "Parked collision still uses the prototype length");
            require(!fleet.overlaps(center+glm::vec3(-.05f,0,halfLength+.1f),center+glm::vec3(.05f,1,halfLength+.2f)),
                    "Parked collision extends beyond the configured length");
            fleet.setDriven(i,true);
            require(std::abs(fleet.pose(i).chassis.halfExtents.z-halfLength)<.0001f,
                    "Driven collision ignored the vehicle length");
        }
        for (int frame=0;frame<180;++frame) fleetWorld->step(1.f/60,[&](float seconds) {
            viewer::prepareVehicleScene(fleet,fleetScene); fleet.beforeStep(seconds);
        });
        for (std::size_t i=0;i<types.size();++i) {
            require(fleet.groundedWheels(i)==(types[i].id=="ural_4320" ? 6 : 4),
                    "Per-type tire sizes failed to support the car");
            require(std::abs(fleet.pose(i).chassis.center.y-viewer::vehiclePivotHeight)<.18f,
                    "Vehicle settled away from its visual ground plane");
        }
        std::cout << "Vehicle configuration, mass, wheel and seat checks passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
