#include "vehicle_road_fixture.hpp"
#include "vehicle_braking.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>

namespace {
using vehicle_fixture::require;
constexpr float dt = vehicle_fixture::stepSeconds;
float heading(const viewer::VehiclePose& pose) {
    const auto forward = pose.chassis.rotation * glm::vec3(0, 0, -1);
    return std::atan2(forward.x, -forward.z);
}
void accelerate(vehicle_fixture::Road& road, float speed) {
    road.cars.drive(0, 1, 0, false);
    for (int frame = 0; frame < 2400; ++frame) {
        road.tick(1);
        if (glm::length(road.cars.velocity(0)) >= speed) return;
    }
    throw std::runtime_error("Stability fixture could not reach the requested road speed");
}
void steeringTap(const viewer::VehicleConfig& config, float speed, float direction) {
    // A long road keeps the slower cars supported throughout their run-up.
    vehicle_fixture::Road road(config, false, 5000);
    accelerate(road, speed);
    float previous = heading(road.cars.pose(0)), squareYawRate = 0, maximumLateYawRate = 0;
    for (int frame = 0; frame < 240; ++frame) {
        road.cars.drive(0, 0, frame < 6 ? direction : 0, false);
        road.tick(1);
        const auto pose = road.cars.pose(0);
        const float current = heading(pose);
        const float yawRate = std::remainder(current - previous, glm::two_pi<float>()) / dt;
        previous = current;
        if (frame >= 60) {
            squareYawRate += yawRate * yawRate;
            maximumLateYawRate = std::max(maximumLateYawRate, std::abs(yawRate));
        }
        require((pose.chassis.rotation * glm::vec3(0, 1, 0)).y > .98f,
                config.name + ": a short steering correction must keep the body upright");
    }
    const float rmsYawRate = std::sqrt(squareYawRate / 180);
    std::cout << config.id << " tap at " << speed << " direction=" << direction
              << " residual yaw rate rms/peak=" << rmsYawRate << '/' << maximumLateYawRate << '\n';
    require(rmsYawRate < .06f && maximumLateYawRate < .16f,
            config.name + ": releasing a steering tap must not leave sustained heading oscillations");
    require(glm::length(road.cars.velocity(0)) > speed * .65f && road.cars.groundedWheels(0) == 4,
            config.name + ": steering recovery must retain road speed and four supported tires");
}
void brakingTurn(const viewer::VehicleConfig& config, float direction) {
    vehicle_fixture::Road road(config, false, 5000);
    accelerate(road, 25);
    const float initialHeading = heading(road.cars.pose(0));
    float maximumSideSpeed = 0, maximumRoll = 0;
    int roadFrames = 0, lockedFrames = 0;
    for (int frame = 0; frame < 300; ++frame) {
        road.cars.drive(0, 0, direction * .2f, true);
        road.tick(1);
        const auto pose = road.cars.pose(0);
        const auto up = pose.chassis.rotation * glm::vec3(0, 1, 0);
        maximumRoll = std::max(maximumRoll, std::abs(std::atan2(up.x, up.y)));
        const auto rear = (config.wheels[2] + config.wheels[3]) * .5f;
        const auto side = pose.chassis.rotation * glm::vec3(1, 0, 0);
        const float sideSpeed = std::abs(glm::dot(road.cars.pointVelocity(0, pose.chassis.center + pose.chassis.rotation * rear), side));
        maximumSideSpeed = std::max(maximumSideSpeed, sideSpeed);
        bool locked = false, atRoadSpeed = false;
        for (const auto& tire : road.cars.wheelTraction(0)) {
            if (std::abs(tire.forwardSpeed) > 5) {
                atRoadSpeed = true;
                locked |= tire.longitudinalSlip / tire.forwardSpeed > .7f;
            }
        }
        roadFrames += atRoadSpeed;
        lockedFrames += locked;
        if (glm::length(road.cars.velocity(0)) < .2f) break;
    }
    const float turn = direction * std::remainder(heading(road.cars.pose(0)) - initialHeading, glm::two_pi<float>());
    std::cout << config.id << " braking turn=" << direction << " heading=" << turn
              << " side speed=" << maximumSideSpeed << " roll=" << maximumRoll << '\n';
    require(turn > .25f && turn < 1.25f && maximumSideSpeed < 2 && maximumRoll < .2f,
            config.name + ": hard braking must retain useful steering without spinning or sliding sideways");
    require(roadFrames > 0 && lockedFrames < roadFrames / 20 &&
            glm::length(road.cars.velocity(0)) < .3f && road.cars.groundedWheels(0) == 4,
            config.name + ": slip-controlled braking must avoid sustained wheel lock and finish stopped");
}
void brakeRelease() {
    viewer::WheelTraction traction;
    traction.motion = viewer::WheelMotion::Rolling;
    traction.normalForce = 3000;
    for (const float direction : {-1.f, 1.f}) {
        traction.forwardSpeed = direction * 20;
        traction.longitudinalSlip = traction.forwardSpeed;
        require(viewer::vehicleBrakeTorque(traction, .3f) == 0, "Locked tires must release braking in both directions");
        traction.longitudinalSlip = -traction.forwardSpeed;
        require(viewer::vehicleBrakeTorque(traction, .3f) > 0, "Excess wheelspin must still receive braking torque");
    }
    traction.forwardSpeed = 0;
    require(viewer::vehicleBrakeTorque(traction, .3f) == 1400, "Parking brakes must retain holding torque");
    traction.motion = viewer::WheelMotion::Airborne; traction.forwardSpeed = 20;
    require(viewer::vehicleBrakeTorque(traction, .3f) == 1400, "Airborne wheels must still brake");
}
} // namespace
int main() {
    try {
        brakeRelease();
        for (const char* filename : {"toyota_corolla_1999.toml", "fiat_126p_maluch_basic.toml", "mercedes_benz_s_500_1995.toml"}) {
            const auto config = viewer::loadVehicleConfig(std::filesystem::path(TEST_VEHICLE_CONFIGS) / filename);
            for (const float direction : {-1.f, 1.f}) {
                for (const float speed : {15.f, 25.f}) steeringTap(config, speed, direction);
                brakingTurn(config, direction);
            }
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
