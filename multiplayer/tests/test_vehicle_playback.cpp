#include "client/vehicle_playback.hpp"
#include "playback_floor.hpp"
#include "client/snapshots.hpp"
#include "vehicle_player.hpp"
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>

namespace {
using namespace multiplayer;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void near(float actual, float expected, const char* message) {
    require(std::abs(actual - expected) < .001f, message);
}

void rotationNear(glm::quat actual, glm::quat expected, const char* message) {
    near(glm::length(actual), 1, "Predicted chassis orientation lost normalization");
    require(std::abs(glm::dot(actual, expected)) > .99999f, message);
}

template<class F> void rejects(F run, const char* message) {
    bool rejected = false;
    try { run(); } catch (const std::exception&) { rejected = true; }
    require(rejected, message);
}

VehicleState car(std::uint32_t id, float x) {
    VehicleState state;
    state.id = id;
    state.chassis.center = {x, 1, 0};
    for (std::size_t i = 0; i < state.wheels.size(); ++i)
        state.wheels[i].center = {x + float(i), .5f, float(i) - 2};
    return state;
}

void confirmedPosesAndStop() {
    auto world = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer vehicles(world);
    VehiclePlayback playback;
    const auto first = car(0, 0);
    auto last = car(0, 12);
    last.chassis.rotation = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0, 1, 0));
    last.velocity = {12, 0, 0};
    for (auto& wheel : last.wheels)
        wheel.rotation = glm::angleAxis(glm::half_pi<float>(), glm::vec3(1, 0, 0));
    playback.push(60, {first});
    playback.push(72, {last});
    playback.apply(vehicles, 72);
    const auto pose = vehicles.pose(0);
    near(pose.chassis.center.x, 12, "Car retained a buffered chassis position");
    near(vehicles.velocity(0).x, 12, "Car did not publish its latest confirmed velocity");
    const auto forward = pose.chassis.rotation * glm::vec3(0, 0, -1);
    near(forward.x, -1, "Car did not publish its latest confirmed chassis rotation");
    near(forward.z, 0, "Chassis rotation lost its confirmed angle");
    for (std::size_t i = 0; i < pose.wheels.size(); ++i) {
        near(pose.wheels[i][3].x, 12 + float(i), "Suspension position did not follow the chassis clock");
        const auto up = glm::mat3(pose.wheels[i]) * glm::vec3(0, 1, 0);
        near(up.y, 0, "Wheel did not retain its latest confirmed rotation");
        near(up.z, 1, "Wheel spin lost its confirmed orientation");
    }
    last.velocity = {};
    playback.push(75, {last});
    playback.push(78, {});
    playback.apply(vehicles, 100);
    near(vehicles.pose(0).chassis.center.x, 12, "Omitted stopped car lost its final position");
    require(vehicles.velocity(0) == glm::vec3(0), "Stopped car retained its former velocity");
    const auto revision = vehicles.poseRevision(0);
    playback.push(81, {});
    playback.apply(vehicles, 103);
    require(vehicles.count() == 1 && !vehicles.simulating(0) && vehicles.poseRevision(0) == revision,
        "An omitted parked car was removed, simulated or moved again");
}

void linearExtrapolation() {
    auto world = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer vehicles(world);
    VehiclePlayback playback;
    auto moving = car(0, .3f);
    moving.velocity = {6, 1, -2};
    moving.chassis.rotation = glm::angleAxis(.4f, glm::vec3(0, 1, 0));
    auto first = car(0, 0); first.chassis.rotation = moving.chassis.rotation;
    playback.push(60, {first, car(1, 10)});
    auto remote = car(1, 12); remote.velocity = {-4, 0, 0};
    remote.chassis.rotation = glm::angleAxis(-.05f, glm::vec3(0, 1, 0));
    playback.push(63, {moving, remote});
    playback.apply(vehicles, 64.5);
    const auto pose = vehicles.pose(0);
    near(pose.chassis.center.x, .45f, "Driver used buffered position instead of current linear prediction");
    near(pose.chassis.center.y, 1.025f, "Driver prediction lost vertical linear velocity");
    near(pose.chassis.center.z, -.05f, "Driver prediction lost lateral linear velocity");
    require(std::abs(glm::dot(pose.chassis.rotation, moving.chassis.rotation)) > .99999f,
        "Linear prediction changed the authoritative chassis orientation");
    for (std::size_t i = 0; i < pose.wheels.size(); ++i)
        require(glm::distance(glm::vec3(pose.wheels[i][3]) - pose.chassis.center,
                    moving.wheels[i].center - moving.chassis.center) < .001f,
            "Predicted wheels drifted away from their chassis");
    near(vehicles.pose(1).chassis.center.x, 11.9f, "Remote car did not extrapolate its own linear velocity");
    rotationNear(vehicles.pose(1).chassis.rotation, glm::angleAxis(-.075f, glm::vec3(0, 1, 0)),
        "Remote car did not extrapolate its own angular velocity");
    const auto center = vehicles.pose(1).chassis.center;
    const auto left = vehicles.pointVelocity(1,center - glm::vec3(.5f,0,0));
    const auto right = vehicles.pointVelocity(1,center + glm::vec3(.5f,0,0));
    near(right.z - left.z, 1, "Predicted riders on opposite sides lost the car's turn at takeoff");
    playback.apply(vehicles, 65.1);
    near(vehicles.pose(0).chassis.center.x, .51f, "Driver position did not advance between server updates");
    playback.apply(vehicles, 1000);
    near(vehicles.pose(0).chassis.center.x, 1.8f, "Packet loss allowed unbounded driving extrapolation");
    playback.apply(vehicles, 2000);
    near(vehicles.pose(0).chassis.center.x, 1.8f, "Driver continued drifting beyond its prediction horizon");
    playback.push(66, {car(0, .6f)}); // An authoritative stop replaces the extrapolation immediately.
    playback.apply(vehicles, 67.5);
    near(vehicles.pose(0).chassis.center.x, .6f, "Authoritative stop retained predicted travel");
    playback.push(69, {});
    playback.push(68, {moving}); // A reordered motion update cannot restart the stopped car.
    playback.apply(vehicles, 72);
    near(vehicles.pose(0).chassis.center.x, .6f, "Sparse or stale updates restarted stopped prediction");
    require(vehicles.simulatedCars().empty(), "Driver extrapolation activated client vehicle physics");
    rejects([&] { playback.apply(vehicles, std::numeric_limits<double>::quiet_NaN()); },
        "Nonfinite vehicle prediction time was accepted");
}

void angularExtrapolation() {
    auto world = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer vehicles(world);
    VehiclePlayback playback;
    auto first = car(0, 0);
    first.chassis.rotation = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0, 1, 0));
    playback.push(60, {first});
    playback.apply(vehicles, 62);
    rotationNear(vehicles.pose(0).chassis.rotation, first.chassis.rotation,
        "First orientation sample guessed angular motion without a previous sample");
    // A world-space turn around a tilted axis exercises yaw, pitch and roll,
    // and does not commute with the initial chassis rotation.
    const auto axis = glm::normalize(glm::vec3(1, 2, 3));
    const auto atAngle = [&](float degrees) {
        return glm::angleAxis(glm::radians(degrees), axis) * first.chassis.rotation;
    };
    auto next = car(0, .3f);
    next.velocity = {6, 0, 0};
    next.reverseLights = true;
    next.damage = 0xd812;
    next.chassis.rotation = -atAngle(3); // Quaternion sign must not change the inferred turn.
    next.wheels[0].rotation = glm::angleAxis(.7f, glm::vec3(1, 0, 0));
    playback.push(63, {next});
    playback.apply(vehicles, 64.5);
    const auto pose = vehicles.pose(0);
    require(pose.reverseLights && !pose.brakeLights, "Playback lost the selected reverse gear");
    require(pose.damage.bits == next.damage, "Playback lost vehicle damage");
    rotationNear(pose.chassis.rotation, atAngle(4.5f), "Driver did not extrapolate full chassis orientation");
    near(pose.chassis.center.x, .45f, "Angular prediction changed the chassis translation");
    const auto extraTurn = glm::angleAxis(glm::radians(1.5f), axis);
    for (std::size_t wheel = 0; wheel < pose.wheels.size(); ++wheel) {
        require(glm::distance(glm::vec3(pose.wheels[wheel][3]), pose.chassis.center +
                    extraTurn * (next.wheels[wheel].center - next.chassis.center)) < .001f,
            "Wheel center did not rotate around the predicted chassis pivot");
        rotationNear(glm::quat_cast(glm::mat3(pose.wheels[wheel])), extraTurn * next.wheels[wheel].rotation,
            "Predicted chassis turn lost the wheel's relative orientation");
    }
    playback.apply(vehicles, 65);
    rotationNear(vehicles.pose(0).chassis.rotation, atAngle(5), "A render frame lost measured angular velocity");
    next.chassis.rotation = atAngle(6); next.chassis.center.x = .6f;
    playback.push(66, {next});
    playback.apply(vehicles, 67.5);
    rotationNear(vehicles.pose(0).chassis.rotation, atAngle(7.5f), "New samples reset a steady angular prediction");
    playback.push(65, {first});
    playback.apply(vehicles, 67.5);
    rotationNear(vehicles.pose(0).chassis.rotation, atAngle(7.5f), "Reordered snapshot changed angular velocity");
    for (const double tick : {1000.0, 2000.0}) {
        playback.apply(vehicles, tick);
        rotationNear(vehicles.pose(0).chassis.rotation, atAngle(21), "Packet loss allowed unbounded angular extrapolation");
    }
    playback.push(69, {});
    playback.apply(vehicles, 2000);
    rotationNear(vehicles.pose(0).chassis.rotation, atAngle(6), "Omitted unchanged car continued predicted rotation");
    require(vehicles.pointVelocity(0, {0,2,1}) == next.velocity, "Rider kept the stopped car's angular motion");
    next.chassis.center.x = .9f;
    playback.push(72, {next});
    playback.apply(vehicles, 75);
    rotationNear(vehicles.pose(0).chassis.rotation, atAngle(6), "Confirmed rotation stop retained old angular velocity");
}

void angularPredictionBoundaries() {
    auto world = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer vehicles(world);
    for (const auto interval : {3u, 60u}) {
        VehiclePlayback playback;
        auto first = car(0, 0), next = first;
        first.chassis.rotation = glm::angleAxis(glm::radians(179.f), glm::vec3(0, 1, 0));
        next.chassis.rotation = glm::angleAxis(glm::radians(-179.f), glm::vec3(0, 1, 0));
        playback.push(60, {first}); playback.push(60 + interval, {next});
        playback.apply(vehicles, 61.5 + interval);
        const float expected = interval == 3 ? -178.f : -179.f;
        rotationNear(vehicles.pose(0).chassis.rotation,
            glm::angleAxis(glm::radians(expected), glm::vec3(0, 1, 0)),
            "Heading wrap or a long sample gap produced incorrect angular prediction");
    }
    VehiclePlayback jump;
    auto next = car(0, 0); next.chassis.rotation = glm::angleAxis(glm::half_pi<float>(), glm::vec3(1, 0, 0));
    jump.push(60, {car(0, 0)}); jump.push(63, {next});
    jump.apply(vehicles, 66);
    rotationNear(vehicles.pose(0).chassis.rotation, next.chassis.rotation,
        "An orientation discontinuity produced a rapid predicted spin");
}

void independentSparseStatesAndReordering() {
    auto world = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer vehicles(world);
    VehiclePlayback playback;
    std::vector<VehicleState> initial;
    for (std::uint32_t id = 0; id < 6; ++id) initial.push_back(car(id, float(id) * 100));
    playback.push(60, initial);
    playback.push(72, {car(5, 512)});
    playback.apply(vehicles, 66);
    require(vehicles.count() == 6, "Sparse existing IDs changed the cached population");
    near(vehicles.pose(5).chassis.center.x, 512, "High sparse ID did not receive its latest confirmed pose");
    near(vehicles.pose(0).chassis.center.x, 0, "An unrelated car update moved a parked car");
    playback.push(75, {car(0, 15)});
    playback.apply(vehicles, 73.5);
    near(vehicles.pose(0).chassis.center.x, 15, "A second car did not receive its latest confirmed pose");
    near(vehicles.pose(5).chassis.center.x, 512, "Omitting one moving car discarded its last pose");
    playback.push(74, {car(0, 999)});
    playback.apply(vehicles, 75);
    near(vehicles.pose(0).chassis.center.x, 15, "An out-of-order snapshot rewound a cached car");
}

void parkedIntervalBeforeMovement() {
    auto world = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer vehicles(world);
    VehiclePlayback playback;
    playback.push(3, {car(0, 20)});
    playback.apply(vehicles, 3);
    playback.push(300, {});
    playback.push(597, {});
    playback.apply(vehicles, 594);
    auto moving = car(0, 20.6f); moving.velocity = {6, 0, 0};
    moving.chassis.rotation = glm::angleAxis(.05f, glm::vec3(0, 1, 0));
    playback.push(600, {moving});
    playback.apply(vehicles, 600);
    near(vehicles.pose(0).chassis.center.x, 20.6f, "New motion started from a historical parked position");
    playback.apply(vehicles, 601.5);
    near(vehicles.pose(0).chassis.center.x, 20.75f, "A previously parked car did not extrapolate its new velocity");
    rotationNear(vehicles.pose(0).chassis.rotation, glm::angleAxis(.075f, glm::vec3(0, 1, 0)),
        "Resumed angular prediction used the full parked interval instead of the last confirmation");
}

void batchValidationIsAtomic() {
    auto world = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer vehicles(world);
    VehiclePlayback playback;
    rejects([&] { playback.push(6, {car(5, 500)}); }, "A new population with missing IDs was accepted");
    playback.push(6, {car(0, 0)});
    rejects([&] { playback.push(12, {car(0, 10), car(2, 200)}); },
        "A sparse new ID with a population hole was accepted");
    playback.push(12, {car(1, 100)});
    playback.apply(vehicles, 12);
    require(vehicles.count() == 2, "Rejected batch left a partial population or consumed its tick");
    near(vehicles.pose(0).chassis.center.x, 0, "Rejected later ID published an earlier pose from the same batch");
    auto changedType = car(1, 101); changedType.type = 1;
    rejects([&] { playback.push(15, {car(0, 10), changedType}); }, "Vehicle type changed during a session");
    rejects([&] { playback.push(15, {car(0, 10), car(0, 11)}); }, "Duplicate car IDs were accepted");
    auto invalid = car(1, 101);
    invalid.wheels[3].center.y = std::numeric_limits<float>::quiet_NaN();
    rejects([&] { playback.push(15, {car(0, 10), invalid}); }, "A nonfinite wheel pose was accepted");
    playback.push(15, {car(1, 101)});
    playback.apply(vehicles, 15);
    near(vehicles.pose(0).chassis.center.x, 0, "Invalid batch partially updated an otherwise valid car");
    near(vehicles.pose(1).chassis.center.x, 101, "Rejected batch prevented a corrected snapshot at the same tick");

    viewer::VehicleLayer empty(world);
    VehiclePlayback missingAsset;
    auto unavailable = car(1, 100); unavailable.type = 1;
    missingAsset.push(1, {car(0, 0), unavailable});
    rejects([&] { missingAsset.apply(empty, 1); }, "A car type absent from session assets was accepted");
    require(empty.count() == 0, "Asset validation created part of an invalid car population");
}

void sparseSnapshotsAndOccupancy(const Options& options) {
    Scene scene(options);
    test_replication::usePlaybackFloor(scene);
    Snapshots playback;
    require(playback.estimatedServerSeconds(1) == 0, "Broadcast clock ran before joining");
    Snapshot first; first.tick = 60; first.vehicles = {car(0, 0)};
    Snapshot moved; moved.tick = 72; moved.vehicles = {car(0, 12)};
    moved.vehicles.front().radioOn = true;
    playback.push(first, 0);
    playback.push(moved, .2);
    playback.apply(scene, .2);
    near(scene.vehicles->pose(0).chassis.center.x, 12, "Remote car retained the shared world's playback buffer");
    Snapshot omitted; omitted.tick = 75;
    playback.push(omitted, .25);
    playback.apply(scene, .25);
    near(scene.vehicles->pose(0).chassis.center.x, 12, "An omitted snapshot moved a stopped car");
    for (std::uint64_t tick = 78; tick <= 210; tick += 3) {
        omitted.tick = tick;
        const double now = double(tick - 60) / 60;
        playback.push(omitted, now);
        playback.apply(scene, now);
    }
    near(scene.vehicles->pose(0).chassis.center.x, 12, "Global snapshot retirement discarded a persistent car");
    require(scene.vehicles->radioOn(0), "Omitted parked car lost its radio");
    Snapshot added; added.tick = 213; added.vehicles = {car(1, 100)};
    auto& driver = added.players.emplace_back(); driver.id = 1; driver.vehicle = 1; driver.seat = 0;
    playback.push(added, 2.55, .025);
    require(std::abs(playback.estimatedServerSeconds(2.6) - 3.625) < 1e-6,
            "Broadcast clock missed packet transit or elapsed time");
    playback.apply(scene, 2.55);
    require(scene.vehicles->count() == 2 && !scene.vehicles->radioOn(1),
            "Newest occupied car was unavailable or inherited the previous car's radio");
    viewer::VehiclePlayer occupied; viewer::Camera camera;
    occupied.followCar(1, *scene.vehicles, camera);
    require(occupied.occupied() && glm::distance(camera.position(), viewer::vehicleSeat(*scene.vehicles, 1, 0)) < .001f,
        "Newest occupancy could not follow an immediately published car");
    Snapshot seated; seated.tick = 216; seated.players = added.players;
    const auto bytes = encode(seated);
    seated = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
    playback.push(seated, 2.6);
    playback.apply(scene, 2.6);
    require(scene.vehicles->count() == 2, "Occupancy without repeated car records lost a cached car");
    seated.tick = 219; seated.players[0].vehicle = 2;
    playback.push(seated, 2.65);
    rejects([&] { playback.apply(scene, 2.65); }, "Occupancy referred to a car absent from persistent state");
}
void vehicleRetry(const Options& options) {
    Scene scene(options);
    test_replication::usePlaybackFloor(scene);
    Snapshots playback;
    Snapshot driving;
    driving.tick = 60; driving.missionAttempt = 2; driving.missionRevision = 4;
    driving.vehicles = {car(0, 100), car(1, 25)};
    auto& old = driving.vehicles[0];
    old.velocity = {8, 0, 0}; old.damage = 2; old.cabinFill = .8f; old.stalled = true;
    old.brakeLights = true;
    auto& driver = driving.players.emplace_back();
    driver.id = 1; driver.vehicle = 0; driver.seat = 0; driver.driving = true;
    playback.push(driving, 0);
    playback.apply(scene, 0);
    const auto parkedRevision = scene.vehicles->poseRevision(1);

    // The truck respawns facing a slightly different direction. The small
    // change in yaw is a new starting pose, not a measured turn.
    Snapshot retry;
    retry.tick = 63; retry.missionAttempt = 3; retry.missionRevision = 6;
    retry.players.emplace_back().id = 1;
    retry.vehicles = {car(0, -30)};
    const auto yaw = [](float angle) { return glm::angleAxis(angle, glm::vec3(0, 1, 0)); };
    retry.vehicles[0].chassis.rotation = yaw(.1f);
    require(playback.push(retry, .05, .05), "Vehicle retry was rejected");
    playback.apply(scene, .05);
    const auto pose = scene.vehicles->pose(0);
    rotationNear(pose.chassis.rotation, yaw(.1f), "Truck predicted a turn across attempts");
    near(pose.chassis.center.x, -30, "Truck kept driving through the retry");
    for (std::size_t wheel = 0; wheel < pose.wheels.size(); ++wheel)
        require(glm::distance(glm::vec3(pose.wheels[wheel][3]), retry.vehicles[0].wheels[wheel].center) < .001f,
            "Wheel retained motion from the previous mission");
    require(!pose.damage.bits && !pose.water.stalled && !pose.water.fill && !pose.brakeLights &&
            scene.vehicles->velocity(0) == glm::vec3(0), "Truck retained damage or velocity on retry");
    require(playback.players().size() == 1 && playback.players()[0].vehicle == noVehicle && !playback.players()[0].driving,
        "Driver remained in the old seat after a retry");
    require(scene.vehicles->count() == 2 && scene.vehicles->poseRevision(1) == parkedRevision,
        "Resetting the truck discarded an omitted parked car");
    driving.tick = 66;
    require(!playback.push(driving, .08), "Old mission's delayed vehicle update was accepted");
    retry.tick = 66;
    retry.vehicles[0].chassis.rotation = yaw(.2f);
    playback.push(retry, .1, .05); playback.apply(scene, .1);
    rotationNear(scene.vehicles->pose(0).chassis.rotation, yaw(.3f), "Fresh truck motion stopped predicting turns");
}

void rejectedRetry(const Options& options) {
    Scene scene(options);
    test_replication::usePlaybackFloor(scene);
    Snapshots playback;
    Snapshot first;
    first.tick = 60; first.missionAttempt = 1; first.vehicles = {car(0, 2)};
    playback.push(first, 0); playback.apply(scene, 0);
    Snapshot retry;
    retry.tick = 63; retry.missionAttempt = 2; retry.vehicles = {car(0, 8), car(0, 10)};
    rejects([&] { playback.push(retry, .05); }, "Duplicate truck was accepted at a mission boundary");
    require(!playback.empty() && playback.latest().tick == 60, "Rejected truck batch erased the current attempt");
    retry.vehicles.pop_back();
    retry.dogs.emplace_back().asset = 3;
    rejects([&] { playback.push(retry, .05); }, "Invalid dog was accepted at a mission boundary");
    require(!playback.empty() && playback.latest().tick == 60, "Rejected dog batch erased the current attempt");
    retry.dogs.clear();
    retry.vehicles = {car(0, 12)};
    require(playback.push(retry, .06), "Corrected truck batch at the same tick was rejected");
    playback.apply(scene, .06);
    near(scene.vehicles->pose(0).chassis.center.x, 12, "Corrected truck batch failed to replace the old pose");
}

void occupantSnapshots(const Options& options) {
    Scene scene(options);
    test_replication::usePlaybackFloor(scene);
    Snapshots playback;
    Snapshot first; first.tick = 60;
    first.vehicles = {car(0, 0), car(1, 10)};
    PlayerState driver; driver.id = 1; driver.vehicle = 0; driver.seat = 0; driver.driving = true;
    PlayerState remote; remote.id = 2; remote.vehicle = 1; remote.seat = 0;
    first.players = {driver, remote};
    playback.push(first, 0, .05);
    auto moved = first; moved.tick = 63;
    moved.vehicles = {car(0, .3f), car(1, 10.3f)};
    moved.vehicles[0].chassis.rotation = glm::angleAxis(.05f, glm::vec3(0, 1, 0));
    for (auto& vehicle : moved.vehicles) vehicle.velocity = {6, 0, 0};
    playback.push(moved, .05, .05);
    playback.apply(scene, .05);
    near(scene.vehicles->pose(0).chassis.center.x, .6f, "Local driver prediction omitted incoming transit");
    near(scene.vehicles->pose(1).chassis.center.x, 10.6f, "Remote car prediction omitted incoming transit");
    viewer::VehiclePlayer occupied; viewer::Camera camera;
    occupied.followCar(driver.vehicle, *scene.vehicles, camera, driver.seat, {}, driver.driving);
    camera.setOrientation(25, 7);
    playback.apply(scene, .075);
    occupied.updateCamera(*scene.vehicles, camera, *scene.collision);
    near(scene.vehicles->pose(0).chassis.center.x, .75f, "Driver prediction did not run between snapshots");
    require(glm::distance(camera.position(), viewer::vehicleSeat(*scene.vehicles, 0, 0)) < .001f,
        "Driver camera did not follow the predicted chassis");
    near(camera.yawDegrees(), 25 - glm::degrees(.025f), "Predicted turn lost the driver's relative mouse yaw");
    near(camera.pitchDegrees(), 7, "Orientation prediction overwrote local mouse pitch");
    near(occupied.mapHeading().value(), -90 - glm::degrees(.125f),
         "First-person driver marker must follow the predicted turn independently of mouse look");

    auto passenger = moved; passenger.tick = 66; passenger.players[0].seat = 1; passenger.players[0].driving = false;
    passenger.vehicles = {car(0, .6f)};
    passenger.vehicles[0].velocity = {6, 0, 0};
    passenger.vehicles[0].chassis.rotation = glm::angleAxis(.1f, glm::vec3(0, 1, 0));
    playback.push(passenger, .1, .05);
    playback.apply(scene, .1);
    near(scene.vehicles->pose(0).chassis.center.x, .9f, "Passenger car retained buffered playback");
    near(scene.vehicles->pose(1).chassis.center.x, 10.9f, "Unoccupied remote car stopped extrapolating");
    occupied.followCar(0, *scene.vehicles, camera, 1);
    camera.setOrientation(25, 7);
    playback.apply(scene, .125);
    occupied.updateCamera(*scene.vehicles, camera, *scene.collision);
    near(scene.vehicles->pose(0).chassis.center.x, 1.05f, "Passenger car did not advance between snapshots");
    require(glm::distance(camera.position(), viewer::vehicleSeat(*scene.vehicles, 0, 1)) < .001f,
        "Passenger camera did not follow its predicted seat");
    near(camera.yawDegrees(), 25 - glm::degrees(.025f), "Predicted passenger turn lost relative mouse yaw");
    near(camera.pitchDegrees(), 7, "Predicted passenger turn overwrote mouse pitch");
    require(!occupied.mapHeading(), "First-person passenger kept the driver's map heading");
    auto exited = passenger; exited.tick = 69;
    exited.players[0].vehicle = noVehicle; exited.players[0].seat = noVehicleSeat;
    exited.vehicles.clear();
    playback.push(exited, .15, .05);
    playback.apply(scene, .15);
    near(scene.vehicles->pose(0).chassis.center.x, 1.2f, "Exiting a car stopped remote position extrapolation");
    require(scene.vehicles->simulatedCars().empty(), "Snapshot prediction allocated detailed vehicle physics");
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Test asset argument missing");
        confirmedPosesAndStop();
        linearExtrapolation();
        angularExtrapolation();
        angularPredictionBoundaries();
        independentSparseStatesAndReordering();
        parkedIntervalBeforeMovement();
        batchValidationIsAtomic();
        Options options; options.map = argv[1]; options.trees = options.forests = false; options.zombieCount = 0;
        sparseSnapshotsAndOccupancy(options);
        vehicleRetry(options);
        rejectedRetry(options);
        occupantSnapshots(options);
        std::cout << "Sparse vehicle states, linear/angular extrapolation and driver/passenger cameras passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
