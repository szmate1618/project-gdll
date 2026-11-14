#include "vehicle_player.hpp"
#include "physics_world.hpp"
#include "physics_scene.hpp"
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
            old.dragAreaM2 == defaults.dragAreaM2, "Old definitions must receive complete road-car powertrain defaults");
    auto partial = legacy;
    partial.insert(partial.find("[suspension]"), "[engine]\nengine_brake_nm = 42\n\n");
    const auto custom = read(partial);
    require(custom.engine.engineBrakeNm == 42 && custom.engine.idleRpm == defaults.engine.idleRpm,
            "Partial engine tables must override only supplied settings");
    for (const std::string body : {
        "[engine]\ntorque_curve = []", "[engine]\ntorque_curve = [[850, 40], [850, 90], [6500, 50]]",
        "[engine]\ntorque_curve = [[850, 40], [5000, 90]]", "[engine]\ntorque_curve = [[850, 0], [6500, 0]]",
        "[engine]\ntorque_curve = [[850, 40], [6500, -1]]", "[engine]\ntorque_curve = [[850, 40], [6500]]",
        "[engine]\ntorque_curve = [[850, 40], [6500, true]]", "[engine]\nlaunch_rpm = 9000",
        "[engine]\nidle_rpm = nan", "[transmission]\nforward_ratios = []",
        "[transmission]\nforward_ratios = [3.5, 4.0]", "[transmission]\nforward_ratios = [3.5, 0]",
        "[transmission]\nforward_ratios = [true]", "[transmission]\nshift_seconds = 0",
        "[transmission]\nreverse_max_rpm = 7000", "[transmission]\ndownshift_rpm = 6000",
        "[resistance]\ndrag_area_m2 = inf", "[resistance]\nrolling_coefficient = -0.1",
        "engine = 1", "transmission = []", "resistance = false"}) {
        auto text = legacy;
        // Root scalar/table-type errors must precede the first TOML section.
        text.insert(body.front() == '[' ? text.find("[suspension]") : 0, body + "\n\n");
        rejects([&] { read(text); });
    }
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
    require(passenger.toggle(cars,passengerRig,world) && passenger.seat()==1 && !cars.simulating(0),
            "Truck passenger must enter without enabling suspension");
    require(driver.toggle(cars,driverRig,world) && driver.driving(), "Truck driver door did not enable driving");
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
    require(passenger.toggle(cars,passengerRig,world) && !passenger.occupied(), "Truck passenger could not exit");
    require(driver.toggle(cars,driverRig,world) && !driver.occupied(), "Truck driver could not exit");
}
}
int main(int argc, char** argv) {
    try {
        require(argc == 2, "Fixture directory missing");
        const auto types = viewer::loadVehicleConfigs(TEST_VEHICLE_CONFIGS);
        require(types.size() == 17 && types[0].id == "toyota_corolla_1999", "Missing car types or unstable default");
        truckEntryAndDriving(viewer::loadVehicleConfig(std::filesystem::path(TEST_VEHICLE_CONFIGS) / "japanese_kei_truck_1990s.toml"));
        for (const auto& c : types) require(c.seats.size() <= 4 && c.seats.size() >= 1 && !c.name.empty(), "Invalid car seats/name");
        std::filesystem::create_directories(argv[1]);
        const auto path = std::filesystem::path(argv[1]) / "car.toml";
        std::ifstream source(std::filesystem::path(TEST_VEHICLE_CONFIGS) / "toyota_corolla_1999.toml");
        const std::string valid((std::istreambuf_iterator<char>(source)), {});
        require(!valid.empty(), "Missing config fixture");
        powertrainDefinitions(valid, path);
        const auto write = [&](const std::string& text) { std::ofstream file(path); file << text; };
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
        require(driveCounts == std::array<std::size_t, 3>{10, 5, 2},
                "The catalog must explicitly select ten front-drive, five rear-drive and two all-wheel-drive variants");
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
                 {"radius_m = 0.2930","radius_m = nan"}}) {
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
            require(fleet.overlaps(center+glm::vec3(-.05f,0,halfLength-.02f),center+glm::vec3(.05f,.1f,halfLength+.02f)),
                    "Parked collision still uses the prototype length");
            require(!fleet.overlaps(center+glm::vec3(-.05f,0,halfLength+.1f),center+glm::vec3(.05f,.1f,halfLength+.2f)),
                    "Parked collision extends beyond the configured length");
            fleet.setDriven(i,true);
            require(std::abs(fleet.pose(i).chassis.halfExtents.z-halfLength)<.0001f,
                    "Driven collision ignored the vehicle length");
        }
        for (int frame=0;frame<180;++frame) fleetWorld->step(1.f/60,[&](float seconds) {
            viewer::prepareVehicleScene(fleet,fleetScene); fleet.beforeStep(seconds);
        });
        for (std::size_t i=0;i<types.size();++i) {
            require(fleet.groundedWheels(i)==4,"Per-type tire sizes failed to support the car");
            require(std::abs(fleet.pose(i).chassis.center.y-viewer::vehiclePivotHeight)<.18f,
                    "Vehicle settled away from its visual ground plane");
        }
        std::cout << "Vehicle configuration, mass, wheel and seat checks passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
