#include "vehicle_cornering.hpp"
#include "vehicle_steering.hpp"
#include "vehicle_road_fixture.hpp"
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void assistanceBounds() {
    viewer::VehicleConfig config;
    std::array<viewer::WheelTraction, 4> tires;
    for (auto& tire : tires) tire.motion = viewer::WheelMotion::Rolling;
    const auto assist = [&](float angle, glm::vec3 velocity, float yaw, bool brake) {
        return viewer::vehicleCorneringAssist(config, angle, velocity, yaw, brake, tires).yawAcceleration;
    };
    require(assist(-.5f, {0, 0, -25}, 0, true) < assist(-.5f, {0, 0, -25}, 0, false),
            "Brake turns must receive more rotation assistance than ordinary corners");
    require(assist(-.05f, {0, 0, -25}, 0, true) == 0 && assist(-.5f, {0, 0, -3}, 0, true) == 0,
            "Small steering taps and parking maneuvers must retain ordinary tire steering");
    require(assist(-.5f, {0, 0, -25}, -2, true) == 0 && assist(0, {0, 0, -25}, -.5f, true) == 0,
            "Assistance must stop after releasing steering or already exceeding the desired rotation");
    require(assist(-.5f, {40, 0, -25}, 0, true) == 0,
            "A car sliding almost sideways must stop receiving extra spin");
    require(assist(-.5f, {0, 0, 15}, 0, true) > 0,
            "Reverse steering must rotate in the opposite direction");
    const glm::vec3 drifting{-8, 0, -25};
    const auto redirected = viewer::vehicleCorneringAssist(config, -.5f, drifting, -.5f, true, tires);
    require(glm::length(redirected.localAcceleration) > 1 &&
            std::abs(glm::dot(redirected.localAcceleration, drifting)) < .0001f,
            "Course assistance must redirect a slide without accelerating along its velocity");
    require(viewer::advanceVehicleSteering(0, -.5f, .1f, 0, true) ==
            viewer::advanceVehicleSteering(0, -.5f, .1f, 0, false), "Parking-speed brake steering must retain its ordinary response");
    tires[0].motion = tires[1].motion = viewer::WheelMotion::Airborne;
    require(assist(-.5f, {0, 0, -25}, 0, true) == 0,
            "Airborne or two-wheel-supported vehicles must not gain arcade rotation");
    const auto target = viewer::vehicleSteeringTarget(1);
    const float ordinary = viewer::advanceVehicleSteering(0, target, .1f, 25);
    const float braking = viewer::advanceVehicleSteering(0, target, .1f, 25, true);
    require(std::abs(braking) > std::abs(ordinary) * 1.5f && std::abs(braking) < .1f,
            "Brake steering must respond faster while brief taps remain small");
}
void setRoadSpeed(vehicle_fixture::Road& road, float speed) {
    // Start every case with the same body and rolling-wheel momentum, independent
    // of engine output and gear changes on the approach to the corner.
    struct Query { viewer::VehicleLayer* cars; float speed; } query{&road.cars, speed};
    b3World_OverlapAABB(road.physics->id(), {{-5, -2, -5}, {5, 5, 5}}, b3DefaultQueryFilter(),
        [](b3ShapeId shape, void* context) {
            auto& q = *static_cast<Query*>(context); const auto body = b3Shape_GetBody(shape);
            if (!q.cars->carForBody(body)) return true;
            b3Body_SetLinearVelocity(body, {0, 0, -q.speed});
            if (b3Body_GetJointCount(body) != 4)
                b3Body_SetAngularVelocity(body, b3MulSV(-q.speed / q.cars->config(0).tireRadius,
                    b3Body_GetWorldVector(body, {0, 1, 0})));
            return true;
        }, &query);
}
struct Turn { float heading, course, distance, speed, slip; };
Turn corner(const viewer::VehicleConfig& config, float speed, float direction, bool brake) {
    vehicle_fixture::Road road(config); setRoadSpeed(road, speed);
    const auto start = road.cars.pose(0).chassis.center;
    road.cars.drive(0, 0, direction, brake);
    float slip = 0;
    for (int frame = 0; frame < 60; ++frame) {
        road.tick(1);
        const auto pose = road.cars.pose(0);
        require((pose.chassis.rotation * glm::vec3(0, 1, 0)).y > .85f,
                "Assisted road corners must remain upright");
        const auto local = glm::conjugate(pose.chassis.rotation) * road.cars.velocity(0);
        slip = std::max(slip, std::abs(local.x));
    }
    const auto pose = road.cars.pose(0);
    const auto forward = pose.chassis.rotation * glm::vec3(0, 0, -1);
    const auto velocity = road.cars.velocity(0);
    const Turn result{direction * std::atan2(forward.x, -forward.z),
        direction * std::atan2(velocity.x, -velocity.z),
        glm::length(pose.chassis.center - start), glm::length(velocity), slip};
    std::cout << config.name << " speed=" << speed << " turn=" << direction << " brake=" << brake
              << " heading=" << result.heading << " course=" << result.course << " distance=" << result.distance
              << " exit speed=" << result.speed << " side slip=" << result.slip << '\n';
    road.cars.drive(0, 0, 0, true); road.tick(300);
    require(glm::length(road.cars.velocity(0)) < .3f && road.cars.groundedWheels(0) == 4,
            "Releasing steering and braking must recover and stop an assisted corner");
    return result;
}
void roadCorners() {
    for (const char* name : {"toyota_corolla_1999.toml", "mercedes_benz_s_500_1995.toml"}) {
        const auto config = viewer::loadVehicleConfig(std::filesystem::path(TEST_VEHICLE_CONFIGS) / name);
        for (float speed : {15.f, 25.f}) for (float direction : {-1.f, 1.f}) {
            const auto ordinary = corner(config, speed, direction, false);
            const auto braking = corner(config, speed, direction, true);
            require(ordinary.heading > .35f && braking.heading > ordinary.heading * 1.15f,
                    "Sustained road-speed input must turn decisively, with stronger rotation under braking");
            require(braking.course > ordinary.course * 1.1f && braking.speed < ordinary.speed && braking.distance > speed * .5f,
                    "Brake turns must bend the actual travel path, slow the car and retain forward momentum");
            require(braking.slip > 1 && braking.heading - braking.course < 1.4f,
                    "Brake turns must produce a bounded slide rather than instantly aligning velocity or spinning backwards");
        }
    }
}
}
int main() {
    try { assistanceBounds(); roadCorners(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
