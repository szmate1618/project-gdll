#include "vehicle_drivetrain.hpp"
#include "vehicle_layer.hpp"
#include "physics_world.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
viewer::VehicleConfig configFor(viewer::VehicleDriveLayout layout) {
    viewer::VehicleConfig config; config.driveLayout = layout;
    config.dragAreaM2 = config.rollingResistance = 0;
    return config;
}
void torqueSharing() {
    using viewer::VehicleDriveLayout;
    for (const auto layout : {VehicleDriveLayout::Front, VehicleDriveLayout::Rear, VehicleDriveLayout::All}) {
        const auto config = configFor(layout);
        const auto torque = viewer::vehicleDriveTorques(config, -1200);
        float total = 0;
        for (int i = 0; i < 4; ++i) {
            const bool driven = layout == VehicleDriveLayout::All || (layout == VehicleDriveLayout::Front ? i < 2 : i >= 2);
            require(driven ? torque[i] < 0 : torque[i] == 0, "Only the selected axle(s) may receive forward drive torque");
            total -= torque[i];
        }
        require(std::abs(total - 1200) < .001f, "Changing the driven axle count must preserve the total torque budget");
        const auto reverse = viewer::vehicleDriveTorques(config, 1200);
        for (int i = 0; i < 4; ++i)
            require(reverse[i] == -torque[i], "Reverse must deliver the same bounded torque to the same driven wheels");
    }
    auto config = configFor(VehicleDriveLayout::Front);
    require(viewer::vehicleDrivenSpinRate(config, {-70, -70, 0, 0}) ==
            viewer::vehicleDrivenSpinRate(config, {-50, -90, 100, -100}),
            "Only driven wheels may contribute to carrier speed, while permitting different inside/outside speeds");
    const auto coast = viewer::vehicleDriveTorques(config, 0);
    require(coast == std::array<float, 4>{}, "Released throttle must not apply drive torque");
}
struct Rig {
    std::shared_ptr<viewer::PhysicsWorld> physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::VehicleLayer cars;
    std::array<b3BodyId, 4> wheels{};
    b3BodyId chassis{};
    explicit Rig(viewer::VehicleDriveLayout layout, bool stand = true) : cars(physics, {configFor(layout)}) {
        cars.add({0, 10, 0}); cars.drive(0, 1, 0, false);
        b3World_OverlapAABB(physics->id(), {{-2, 7, -3}, {2, 13, 3}}, b3DefaultQueryFilter(),
            [](b3ShapeId shape, void* context) {
                auto& rig = *static_cast<Rig*>(context);
                const auto body = b3Shape_GetBody(shape);
                if (!rig.cars.carForBody(body)) return true;
                if (b3Body_GetJointCount(body) == 4) rig.chassis = body;
                else {
                    const auto p = b3Body_GetPosition(body);
                    rig.wheels[(p.z < 0 ? 0 : 2) + (p.x < 0 ? 0 : 1)] = body;
                }
                return true;
            }, this);
        require(b3Body_IsValid(chassis), "Drivetrain fixture needs an active chassis");
        for (const auto wheel : wheels) require(b3Body_IsValid(wheel), "Drivetrain fixture needs four actual wheel bodies");
        if (stand) {
            // Pin the centers to the test stand, leaving the wheels free to spin.
            auto anchor = b3DefaultBodyDef();
            const auto standBody = b3CreateBody(physics->id(), &anchor);
            auto fixed = b3DefaultMotionLockJointDef();
            fixed.base.bodyIdA = standBody;
            fixed.lockLinearX = fixed.lockLinearY = fixed.lockLinearZ = true;
            const auto pin = [&](b3BodyId body) {
                fixed.base.bodyIdB = body;
                const auto p = b3Body_GetPosition(body);
                fixed.base.localFrameA.p = {p.x, p.y, p.z};
                b3CreateMotionLockJoint(physics->id(), &fixed);
            };
            for (const auto wheel : wheels) pin(wheel);
            pin(chassis);
            b3Body_SetFixedRotation(chassis, true);
        }
    }
    void tick(int frames) {
        for (int i = 0; i < frames; ++i) physics->step(1.f / 60, [&](float seconds) { cars.beforeStep(seconds); });
    }
    float spin(int wheel) const {
        const auto axle = b3Body_GetWorldVector(wheels[wheel], {0, 1, 0});
        return b3Dot(b3Sub(b3Body_GetAngularVelocity(wheels[wheel]), b3Body_GetAngularVelocity(chassis)), axle);
    }
    void setSpin(int wheel, float rate) {
        b3Body_SetAngularVelocity(wheels[wheel], b3MulSV(rate, b3Body_GetWorldVector(wheels[wheel], {0, 1, 0})));
    }
};
void physicalRoutingAndBrakes() {
    using viewer::VehicleDriveLayout;
    for (const auto layout : {VehicleDriveLayout::Front, VehicleDriveLayout::Rear, VehicleDriveLayout::All}) {
        Rig rig(layout); rig.tick(30);
        for (int i = 0; i < 4; ++i) {
            const bool driven = layout == VehicleDriveLayout::All || (layout == VehicleDriveLayout::Front ? i < 2 : i >= 2);
            require(driven ? rig.spin(i) < -5 : std::abs(rig.spin(i)) < .1f,
                    "The live controller must spin only driven wheels, including on a test stand without ground support");
            rig.setSpin(i, -30);
        }
        rig.cars.drive(0, 0, 0, true); rig.tick(30);
        for (int i = 0; i < 4; ++i)
            require(std::abs(rig.spin(i)) < .1f, "Service brakes must stop driven and undriven wheels alike");
    }
}
void physicalDifferential() {
    Rig rig(viewer::VehicleDriveLayout::Front);
    b3Body_SetFixedRotation(rig.wheels[1], true);
    rig.tick(600);
    const auto& config = rig.cars.config(0);
    const float carrierLimit = config.engine.redlineRpm * glm::two_pi<float>() /
        (60 * viewer::vehicleGearRatio(config.transmission, rig.cars.powertrain(0).gear));
    std::cout << "open differential unloaded/locked spin=" << rig.spin(0) << ',' << rig.spin(1) << '\n';
    require(rig.cars.powertrain(0).gear == 1 &&
            std::abs(rig.spin(0) / (2 * carrierLimit) + 1) < .05f,
            "An unloaded tire must spin at twice carrier speed without wheelspin causing upshifts at a standstill");

    Rig corner(viewer::VehicleDriveLayout::Front);
    corner.setSpin(0, -50); corner.setSpin(1, -90); corner.tick(30);
    require(std::abs(corner.spin(0) - corner.spin(1)) > 35,
            "Physical wheel speeds must remain different while engine torque is shared through the open differential");
}
void airborneMomentum() {
    Rig rig(viewer::VehicleDriveLayout::All, false);
    const std::array<b3BodyId, 5> bodies{{rig.chassis, rig.wheels[0], rig.wheels[1], rig.wheels[2], rig.wheels[3]}};
    // World-relative aerodynamic/rolling damping is an external momentum sink.
    // Disable it to isolate the wheel/chassis drive reaction in free fall.
    for (const auto body : bodies) {
        b3Body_SetAngularDamping(body, 0);
        b3Body_SetLinearDamping(body, 0);
    }
    rig.tick(30);
    b3Vec3 momentum{}, weightedCenter{}; float totalMass = 0;
    for (const auto body : bodies) {
        const float mass = b3Body_GetMass(body);
        const auto p = b3Body_GetWorldCenter(body);
        weightedCenter = b3Add(weightedCenter, b3MulSV(mass, {float(p.x), float(p.y), float(p.z)}));
        momentum = b3Add(momentum, b3MulSV(mass, b3Body_GetLinearVelocity(body)));
        totalMass += mass;
    }
    const auto center = b3MulSV(1 / totalMass, weightedCenter);
    const auto velocity = b3MulSV(1 / totalMass, momentum);
    b3Vec3 angularMomentum{};
    for (const auto body : bodies) {
        const auto rotation = b3Body_GetRotation(body);
        const auto localSpin = b3InvRotateVector(rotation, b3Body_GetAngularVelocity(body));
        const auto spinMomentum = b3RotateVector(rotation, b3MulMV(b3Body_GetLocalRotationalInertia(body), localSpin));
        const auto p = b3Body_GetWorldCenter(body);
        const auto lever = b3Sub({float(p.x), float(p.y), float(p.z)}, center);
        const auto relativeMomentum = b3MulSV(b3Body_GetMass(body), b3Sub(b3Body_GetLinearVelocity(body), velocity));
        angularMomentum = b3Add(angularMomentum, b3Add(spinMomentum, b3Cross(lever, relativeMomentum)));
    }
    std::cout << "airborne angular momentum=" << b3Length(angularMomentum) << '\n';
    require(std::hypot(momentum.x, momentum.z) < .1f && rig.spin(0) < -5 && rig.cars.groundedWheels(0) == 0 &&
            rig.cars.pose(0).chassis.center.y < 9,
            "Airborne wheel spin and chassis reaction must conserve horizontal momentum without supplying propulsion");
    require(b3Length(angularMomentum) < 2,
            "Internal drive torque must conserve angular momentum through its opposite chassis reaction");
}
}
int main() {
    try { torqueSharing(); physicalRoutingAndBrakes(); physicalDifferential(); airborneMomentum(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
