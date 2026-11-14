#include "physics_world.hpp"
#include "vehicle_layer.hpp"
#include "vehicle_suspension.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr float stepSeconds = 1.f / 60;
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
struct Fixture {
    std::shared_ptr<viewer::PhysicsWorld> physics = std::make_shared<viewer::PhysicsWorld>();
    b3MeshData* mesh = nullptr;
    b3BodyId floor{};
    viewer::VehicleLayer cars;

    explicit Fixture(const viewer::VehicleConfig& config, bool bump = false) : cars(physics, {config}) {
        // Match the town's triangle ground and material, without loading map assets.
        std::vector<b3Vec3> vertices;
        std::vector<int32_t> indices;
        const std::vector<glm::vec2> sections = bump ?
            std::vector<glm::vec2>{{250, 0}, {-10, 0}, {-11, .08f}, {-12, .08f}, {-13, 0}, {-250, 0}} :
            std::vector<glm::vec2>{{250, 0}, {-250, 0}};
        for (const auto section : sections) {
            vertices.push_back({-80, section.y, section.x}); vertices.push_back({80, section.y, section.x});
            if (vertices.size() < 4) continue;
            const auto a = static_cast<int32_t>(vertices.size()) - 4;
            indices.insert(indices.end(), {a, a + 1, a + 3, a, a + 3, a + 2});
        }
        b3MeshDef definition{};
        definition.vertices = vertices.data(); definition.vertexCount = static_cast<int32_t>(vertices.size());
        definition.indices = indices.data(); definition.triangleCount = static_cast<int32_t>(indices.size() / 3);
        definition.weldVertices = true; definition.weldTolerance = .0001f;
        definition.identifyEdges = true;
        mesh = b3CreateMesh(&definition, nullptr, 0);
        require(mesh != nullptr, "Cannot create handling fixture ground");
        auto body = b3DefaultBodyDef(); floor = b3CreateBody(physics->id(), &body);
        auto shape = b3DefaultShapeDef(); shape.baseMaterial.friction = .6f;
        b3CreateMeshShape(floor, &shape, mesh, {1, 1, 1});
        cars.add({0, .8f, 0}); cars.setDriven(0, true);
        tick(120);
        require(cars.groundedWheels(0) == 4, config.name + ": fixture must load all four tires");
    }
    ~Fixture() {
        b3DestroyBody(floor);
        b3DestroyMesh(mesh);
    }
    void tick(int frames) {
        for (int i = 0; i < frames; ++i)
            physics->step(stepSeconds, [&](float seconds) { cars.beforeStep(seconds); });
    }
};
void cruiseStep(Fixture& f, float steering) {
    const float pedal = std::clamp((3.5f - glm::length(f.cars.velocity(0))) * .4f, 0.f, 1.f);
    f.cars.drive(0, pedal, steering, false); f.tick(1);
}
void accelerateToRoadSpeed(Fixture& f) {
    f.cars.drive(0, 1, 0, false);
    for (int frame = 0; frame < 600; ++frame) {
        f.tick(1);
        if (glm::length(f.cars.velocity(0)) >= 15) return;
    }
    throw std::runtime_error("Road-speed fixture could not reach 15 m/s within ten seconds");
}
float heading(const viewer::VehiclePose& pose) {
    const auto forward = pose.chassis.rotation * glm::vec3(0, 0, -1);
    return std::atan2(forward.x, -forward.z);
}
float frontAngle(const viewer::VehiclePose& pose, std::size_t wheel) {
    // Cylinder-local Y is the axle. Its direction survives wheel spin.
    const auto axle = glm::conjugate(pose.chassis.rotation) * glm::vec3(pose.wheels[wheel][1]);
    return std::atan2(axle.z, axle.x);
}
float rearAxleSideSpeed(const viewer::VehicleLayer& cars, const viewer::VehiclePose& pose, glm::vec3 localAxle) {
    const auto lateral = pose.chassis.rotation * glm::vec3(1, 0, 0);
    const auto axlePosition = pose.chassis.center + pose.chassis.rotation * localAxle;
    return std::abs(glm::dot(cars.pointVelocity(0, axlePosition), lateral));
}
void loadedSteering(const viewer::VehicleConfig& config, float direction) {
    Fixture f(config);
    f.cars.drive(0, 0, direction, false); f.tick(90);
    const auto pose = f.cars.pose(0);
    const std::size_t inner = direction > 0 ? 1 : 0, outer = 1 - inner;
    const float inside = direction * frontAngle(pose, inner);
    const float outside = direction * frontAngle(pose, outer);
    std::cout << config.name << " stationary steering=" << inside << ',' << outside << '\n';
    require(inside > .50f && outside > .38f,
            config.name + ": loaded front tires must attain useful full steering lock");
    require(inside > outside + .03f,
            config.name + ": inside front tire must turn farther to avoid parking-speed scrub");
    require(glm::length(f.cars.velocity(0)) < .3f,
            config.name + ": steering stationary tires must not launch the chassis");
}
void lowSpeedTurn(const viewer::VehicleConfig& config, float direction) {
    Fixture f(config);
    // Hold a matched low road speed; throttle now controls torque, not a speed cap.
    for (int i = 0; i < 180; ++i) cruiseStep(f, 0);
    for (int i = 0; i < 60; ++i) cruiseStep(f, direction);
    auto previous = f.cars.pose(0);
    float distance = 0, yaw = 0, rearSlide = 0, minimumSpeed = 100, maximumSpeed = 0;
    const glm::vec3 rearAxle = (config.wheels[2] + config.wheels[3]) * .5f;
    constexpr int frames = 240;
    for (int frame = 0; frame < frames; ++frame) {
        cruiseStep(f, direction);
        const auto pose = f.cars.pose(0);
        const auto displacement = pose.chassis.center - previous.chassis.center;
        distance += std::hypot(displacement.x, displacement.z);
        yaw += std::remainder(heading(pose) - heading(previous), glm::two_pi<float>());
        const float speed = glm::length(f.cars.velocity(0));
        minimumSpeed = std::min(minimumSpeed, speed); maximumSpeed = std::max(maximumSpeed, speed);
        // COM velocity has a legitimate sideways component while cornering.
        // The unsteered rear axle's velocity is the relevant sideways slip.
        rearSlide += rearAxleSideSpeed(f.cars, pose, rearAxle);
        previous = pose;
    }
    const float wheelbase = rearAxle.z - (config.wheels[0].z + config.wheels[1].z) * .5f;
    const float radius = distance / std::abs(yaw);
    std::cout << config.name << " turn=" << direction << " speed=" << minimumSpeed << ',' << maximumSpeed
              << " radius=" << radius << " rear slide=" << rearSlide / frames << '\n';
    require(minimumSpeed > 2 && maximumSpeed < 4,
            config.name + ": turning fixture must remain in the low-speed range");
    require(direction * yaw > .7f && radius < 2.5f * wheelbase,
            config.name + ": sustained full-lock turns must have a tight low-speed radius");
    require(rearSlide / frames < .35f,
            config.name + ": low-speed corners must retain rear tire grip");

    f.cars.drive(0, 0, direction, false);
    float coastSlide = 0;
    const float initialHeading = heading(previous);
    for (int frame = 0; frame < 60; ++frame) {
        f.tick(1);
        coastSlide += rearAxleSideSpeed(f.cars, f.cars.pose(0), rearAxle);
    }
    const float coastTurn = std::remainder(heading(f.cars.pose(0)) - initialHeading, glm::two_pi<float>());
    std::cout << config.name << " coast speed=" << glm::length(f.cars.velocity(0))
              << " rear slide=" << coastSlide / 60 << '\n';
    require(direction * coastTurn > .15f && glm::length(f.cars.velocity(0)) > 1.5f && coastSlide / 60 < .35f,
            config.name + ": coasting through a low-speed corner must preserve tire grip");
}
void sidewaysRecovery(const viewer::VehicleConfig& config) {
    Fixture f(config);
    f.cars.drive(0, 0, 0, false);
    const auto start = f.cars.pose(0).chassis.center;
    f.cars.applyImpulse(0, {config.weightKg * 3, 0, 0}, start);
    f.tick(45);
    const auto finish = f.cars.pose(0).chassis.center;
    std::cout << config.name << " skid distance=" << finish.x - start.x
              << " remaining speed=" << glm::length(f.cars.velocity(0)) << '\n';
    require(glm::length(f.cars.velocity(0)) < .35f && finish.x - start.x < 1.2f,
            config.name + ": dry-ground tires must promptly arrest a sideways skid");
}
void rideHeightAndAxleLoads() {
    const auto types = viewer::loadVehicleConfigs(TEST_VEHICLE_CONFIGS);
    for (const auto& config : types) {
        Fixture f(config);
        float frontLoad = 0, rearLoad = 0;
        for (int frame = 0; frame < 60; ++frame) {
            f.tick(1);
            const auto traction = f.cars.wheelTraction(0);
            frontLoad += traction[0].normalForce + traction[1].normalForce;
            rearLoad += traction[2].normalForce + traction[3].normalForce;
        }
        const auto pose = f.cars.pose(0);
        const auto forward = pose.chassis.rotation * glm::vec3(0, 0, -1);
        std::cout << config.name << " ride height=" << pose.chassis.center.y
                  << " front load fraction=" << frontLoad / (frontLoad + rearLoad) << '\n';
        require(std::abs(pose.chassis.center.y - viewer::vehiclePivotHeight) < .025f && std::abs(forward.y) < .015f,
                config.name + ": preloaded suspension must settle level at the published ride height");
        const float expectedFront = ((config.weightKg - 100) * config.suspension.frontWeightFraction + 50) / config.weightKg;
        require(std::abs(frontLoad / (frontLoad + rearLoad) - expectedFront) < .025f,
                config.name + ": physical axle loads must match the configured chassis weight distribution");
        const float weight = config.weightKg * std::abs(b3World_GetGravity(f.physics->id()).y);
        std::cout << "support force=" << (frontLoad + rearLoad) / 60 << " weight=" << weight << '\n';
        require(std::abs((frontLoad + rearLoad) / 60 - weight) < weight * .05f,
                config.name + ": tires must support the full car without chassis-ground contact");
    }
}
float bounceTravel(viewer::VehicleConfig config, float frequency) {
    config.suspension.frontFrequencyHz = config.suspension.rearFrequencyHz = frequency;
    Fixture f(config);
    const auto initial = f.cars.pose(0).chassis.center;
    // A vertical chassis impulse excites the springs while the tires remain physical bodies.
    f.cars.applyImpulse(0, {0, config.weightKg * .8f, 0}, initial);
    float maximumRise = 0;
    for (int frame = 0; frame < 180; ++frame) {
        f.tick(1);
        const auto pose = f.cars.pose(0);
        maximumRise = std::max(maximumRise, pose.chassis.center.y - initial.y);
        require((pose.chassis.rotation * glm::vec3(0, 1, 0)).y > .98f,
                "A modest vertical bump must not destabilize the chassis");
    }
    require(std::abs(f.cars.pose(0).chassis.center.y - initial.y) < .015f &&
            glm::length(f.cars.velocity(0)) < .08f && f.cars.groundedWheels(0) == 4,
            "Damped suspension must recover its ride height and four-wheel support after a bump");
    return maximumRise;
}
void suspensionResponse() {
    viewer::VehicleConfig config;
    const float softRise = bounceTravel(config, 1.2f), firmRise = bounceTravel(config, 2.2f);
    std::cout << "bump rise soft=" << softRise << " firm=" << firmRise << '\n';
    require(softRise > firmRise * 1.3f && softRise < config.suspension.droopTravel,
            "Softer springs must produce measurably more body travel without reaching the droop stops");

    Fixture f(config);
    f.cars.drive(0, 1, 0, false);
    float accelerationPitch = 0;
    for (int frame = 0; frame < 120; ++frame) {
        f.tick(1);
        const auto forward = f.cars.pose(0).chassis.rotation * glm::vec3(0, 0, -1);
        accelerationPitch = std::max(accelerationPitch, forward.y);
    }
    f.cars.drive(0, 0, 0, true);
    float brakingPitch = 0;
    for (int frame = 0; frame < 90; ++frame) {
        f.tick(1);
        const auto forward = f.cars.pose(0).chassis.rotation * glm::vec3(0, 0, -1);
        brakingPitch = std::max(brakingPitch, -forward.y);
    }
    std::cout << "pitch acceleration=" << accelerationPitch << " braking=" << brakingPitch << '\n';
    require(accelerationPitch > .008f && brakingPitch > .008f &&
            accelerationPitch < .15f && brakingPitch < .2f,
            "Suspension must physically squat on acceleration and dive under braking without excessive pitch");
    require(glm::length(f.cars.velocity(0)) < .3f, "Suspension changes must retain effective braking");
}
void unevenRoad(const viewer::VehicleConfig& config) {
    Fixture f(config, true);
    float maximumRise = 0, maximumPitch = 0;
    bool crossed = false;
    for (int frame = 0; frame < 600; ++frame) {
        cruiseStep(f, 0);
        const auto pose = f.cars.pose(0);
        maximumRise = std::max(maximumRise, pose.chassis.center.y - viewer::vehiclePivotHeight);
        maximumPitch = std::max(maximumPitch, std::abs((pose.chassis.rotation * glm::vec3(0, 0, -1)).y));
        require((pose.chassis.rotation * glm::vec3(0, 1, 0)).y > .97f && std::abs(pose.chassis.center.x) < .3f,
                config.name + ": an ordinary road hump must not flip or deflect the car");
        if (pose.chassis.center.z < -20) { crossed = true; break; }
    }
    std::cout << config.name << " hump body rise=" << maximumRise << " pitch=" << maximumPitch << '\n';
    require(crossed && maximumRise > .03f && maximumRise < .18f && maximumPitch < .2f,
            config.name + ": wheels and suspension must traverse a real triangle-mesh road hump");
    f.cars.drive(0, 0, 0, true); f.tick(180);
    require(std::abs(f.cars.pose(0).chassis.center.y - viewer::vehiclePivotHeight) < .025f &&
            f.cars.groundedWheels(0) == 4 && glm::length(f.cars.velocity(0)) < .3f,
            config.name + ": suspension must settle after leaving the road hump");
}
void lateralBreakawayAndSlide(const viewer::VehicleConfig& config) {
    // A known sideways load isolates the dry-road tire limit from steering,
    // motor torque and yaw. Apply it at the actual chassis COM.
    for (const float demand : {.65f, 1.05f}) {
        Fixture f(config); f.cars.drive(0, 0, 0, false);
        const auto start = f.cars.pose(0).chassis.center;
        const float gravity = std::abs(b3World_GetGravity(f.physics->id()).y);
        for (int frame = 0; frame < 30; ++frame) {
            const auto pose = f.cars.pose(0);
            f.cars.applyImpulse(0, {config.weightKg * gravity * demand * stepSeconds, 0, 0},
                               pose.chassis.center + pose.chassis.rotation * viewer::vehicleChassisCenterOfMass(config));
            f.tick(1);
        }
        const float speed = f.cars.velocity(0).x;
        const float distance = f.cars.pose(0).chassis.center.x - start.x;
        std::cout << "lateral demand=" << demand << " g, speed=" << speed << " distance=" << distance << '\n';
        if (demand < 1)
            require(std::abs(speed) < .25f && std::abs(distance) < .15f,
                    "Dry-road tires must hold a moderate sideways load without sustained sliding");
        else
            require(speed > 1 && distance > .25f,
                    "A sideways load exceeding ordinary-road grip must cause measurable breakaway");
    }
    Fixture f(config); f.cars.drive(0, 0, 0, false);
    const auto start = f.cars.pose(0).chassis.center;
    f.cars.applyImpulse(0, {config.weightKg * 5, 0, 0}, start + viewer::vehicleChassisCenterOfMass(config));
    f.tick(21);
    require(f.cars.velocity(0).x > 1.7f, "A developed 5 m/s sideways skid must persist past 0.35 seconds");
    f.tick(99);
    const float distance = f.cars.pose(0).chassis.center.x - start.x;
    std::cout << "developed sideways skid distance=" << distance << '\n';
    require(distance > 1.5f && distance < 2.2f && glm::length(f.cars.velocity(0)) < .3f,
            "A sideways skid must dissipate over a plausible distance and recover without snapping to a stop");
}
void lockedWheelBraking(const viewer::VehicleConfig& config) {
    Fixture f(config); accelerateToRoadSpeed(f);
    const auto entryVelocity = f.cars.velocity(0);
    const auto direction = glm::normalize(glm::vec3(entryVelocity.x, 0, entryVelocity.z));
    const auto sideways = glm::cross(direction, glm::vec3(0, 1, 0));
    const float speed = std::hypot(entryVelocity.x, entryVelocity.z);
    require(speed > 12 && speed < 20, "Braking fixture must reach road speed");
    const auto start = f.cars.pose(0).chassis.center;
    f.cars.drive(0, 0, 0, true);
    int slidingFrames = 0, frames = 0;
    for (; frames < 240; ++frames) {
        f.tick(1);
        bool sliding = false;
        for (const auto wheel : f.cars.wheelTraction(0)) sliding |= wheel.longitudinalSliding;
        slidingFrames += sliding;
        if (glm::length(f.cars.velocity(0)) < .2f) break;
    }
    const auto displacement = f.cars.pose(0).chassis.center - start;
    const float distance = glm::dot(displacement, direction);
    const float lateralTravel = glm::dot(displacement, sideways);
    const float gravity = std::abs(b3World_GetGravity(f.physics->id()).y);
    const float meanDeceleration = speed * speed / (2 * distance * gravity);
    std::cout << "locked-wheel braking from=" << speed << " distance=" << distance
              << " mean deceleration=" << meanDeceleration << " g, lateral travel="
              << lateralTravel << ", grounded=" << f.cars.groundedWheels(0) << '\n';
    require(frames < 240 && slidingFrames > frames * .7f && meanDeceleration > .6f && meanDeceleration < .85f,
            "Locked-wheel braking must produce a sustained skid with lower deceleration than peak dry-road grip");
    require(std::abs(lateralTravel) < .3f && f.cars.groundedWheels(0) == 4,
            "Straight braking must remain stable and supported");
}
void poweredCornerLayouts() {
    struct Slip { float front = 0, rear = 0, rearSideways = 0; };
    std::array<Slip, 3> slips{};
    const std::array<viewer::VehicleDriveLayout, 3> layouts{{viewer::VehicleDriveLayout::Front,
        viewer::VehicleDriveLayout::Rear, viewer::VehicleDriveLayout::All}};
    for (std::size_t layout = 0; layout < layouts.size(); ++layout) {
        viewer::VehicleConfig config; config.driveLayout = layouts[layout];
        // A common high-output, single-ratio fixture isolates axle grip from
        // engine differences and shift timing during the measured corner.
        for (auto& point : config.engine.torqueCurve) point.torqueNm *= 2;
        config.transmission.forwardRatios = {2.5f};
        Fixture f(config); f.cars.drive(0, 1, 0, false);
        for (int frame = 0; frame < 600 && glm::length(f.cars.velocity(0)) < 10; ++frame) f.tick(1);
        require(glm::length(f.cars.velocity(0)) >= 10, "Powered-corner layouts must reach the same entry speed");
        f.cars.drive(0, 1, .35f, false);
        for (int frame = 0; frame < 90; ++frame) {
            f.tick(1);
            const auto t = f.cars.wheelTraction(0);
            slips[layout].front += (std::abs(t[0].longitudinalSlip) + std::abs(t[1].longitudinalSlip)) / 180;
            slips[layout].rear += (std::abs(t[2].longitudinalSlip) + std::abs(t[3].longitudinalSlip)) / 180;
            slips[layout].rearSideways += (std::abs(t[2].lateralSlip) + std::abs(t[3].lateralSlip)) / 180;
            require((f.cars.pose(0).chassis.rotation * glm::vec3(0, 1, 0)).y > .85f,
                    "Powered road corners must remain upright across driven-axle layouts");
        }
        std::cout << "powered layout=" << layout << " longitudinal slip=" << slips[layout].front << ','
                  << slips[layout].rear << " rear lateral slip=" << slips[layout].rearSideways << '\n';
    }
    require(slips[0].rear < 1 && slips[1].front < 1 &&
            slips[0].front > slips[0].rear + 3 && slips[1].rear > slips[1].front + 3 &&
            slips[2].front + slips[2].rear < std::min(slips[0].front + slips[0].rear, slips[1].front + slips[1].rear),
            "Power-on wheelspin must follow the driven axle, with AWD sharing the load across both axles");
    require(slips[1].rearSideways > slips[0].rearSideways + .5f,
            "Rear drive must consume more rear lateral grip than front drive in the matched powered corner");
}
void heldRoadSpeedLock(const viewer::VehicleConfig& config) {
    for (const float direction : {-1.f, 1.f}) {
        Fixture f(config); accelerateToRoadSpeed(f);
        const float entrySpeed = glm::length(f.cars.velocity(0));
        require(entrySpeed > 14, "Held-steering fixture must reach road speed");
        f.cars.drive(0, 0, direction, false); f.tick(6);
        auto pose = f.cars.pose(0);
        const float tapAngle = (std::abs(frontAngle(pose, 0)) + std::abs(frontAngle(pose, 1))) * .5f;
        require(tapAngle > .02f && tapAngle < .14f,
                "A 100 ms road-speed correction must produce a small physical wheel angle");
        f.tick(54); pose = f.cars.pose(0);
        std::cout << "held steering=" << direction << " tap angle=" << glm::degrees(tapAngle)
                  << " held angles=" << glm::degrees(frontAngle(pose, 0)) << ',' << glm::degrees(frontAngle(pose, 1)) << '\n';
        require(direction * frontAngle(pose, 0) > .4f && direction * frontAngle(pose, 1) > .4f &&
                glm::length(f.cars.velocity(0)) > 10,
                "Holding steering must attain large wheel angles while still travelling at road speed");
        f.cars.drive(0, 0, 0, false); f.tick(20); pose = f.cars.pose(0);
        require(std::abs(frontAngle(pose, 0)) < .03f && std::abs(frontAngle(pose, 1)) < .03f &&
                glm::length(f.cars.velocity(0)) > entrySpeed * .5f,
                "Releasing steering must recenter the wheels while retaining physical momentum");
    }
}
void fastCornerRecovery(const viewer::VehicleConfig& config, float steering, bool expectSkid) {
    Fixture f(config);
    accelerateToRoadSpeed(f);
    require(glm::length(f.cars.velocity(0)) > 10, "Fast-corner fixture must reach road speed");
    f.cars.drive(0, 0, steering, false);
    float maximumRoll = 0, frontSlip = 0; int slidingFrames = 0;
    for (int frame = 0; frame < 120; ++frame) {
        f.tick(1);
        const auto pose = f.cars.pose(0);
        const auto up = pose.chassis.rotation * glm::vec3(0, 1, 0);
        maximumRoll = std::max(maximumRoll, std::abs(std::atan2(up.x, up.y)));
        require(std::isfinite(glm::length(f.cars.velocity(0))) && up.y > .85f,
                "Ordinary fast cornering must remain finite and upright");
        const auto traction = f.cars.wheelTraction(0);
        frontSlip = std::max(frontSlip, std::max(std::abs(traction[0].lateralSlip), std::abs(traction[1].lateralSlip)));
        bool sliding = false;
        for (const auto wheel : traction) sliding |= wheel.lateralSliding;
        slidingFrames += sliding;
    }
    std::cout << "fast corner steering=" << steering << " roll=" << maximumRoll
              << " front slip=" << frontSlip << " sliding frames=" << slidingFrames << '\n';
    require(maximumRoll < .45f, "Fast cornering must produce bounded physical body roll");
    if (expectSkid)
        require(maximumRoll > .01f && slidingFrames >= 60 && frontSlip > 2,
                "A sharp road-speed corner must exceed tire grip and produce a sustained, measurable skid");
    else
        require(slidingFrames == 0 && frontSlip < 1.5f,
                "Gentle road-speed cornering must retain grip");
    f.cars.drive(0, 0, 0, true); f.tick(240);
    require(glm::length(f.cars.velocity(0)) < .3f && f.cars.groundedWheels(0) == 4,
            "The car must recover and brake after a fast corner");
}
} // namespace
int main() {
    try {
        rideHeightAndAxleLoads(); suspensionResponse();
        const auto corolla = viewer::loadVehicleConfig(std::filesystem::path(TEST_VEHICLE_CONFIGS) / "toyota_corolla_1999.toml");
        lateralBreakawayAndSlide(corolla); lockedWheelBraking(corolla); poweredCornerLayouts(); heldRoadSpeedLock(corolla);
        fastCornerRecovery(corolla, .15f, false); fastCornerRecovery(corolla, .65f, true);
        const std::array<viewer::VehicleConfig, 3> cases{{viewer::VehicleConfig{}, corolla,
            viewer::loadVehicleConfig(std::filesystem::path(TEST_VEHICLE_CONFIGS) / "mercedes_benz_s_500_1995.toml")}};
        for (const auto& config : cases) {
            unevenRoad(config);
            for (float direction : {-1.f, 1.f}) {
                loadedSteering(config, direction);
                lowSpeedTurn(config, direction);
            }
            sidewaysRecovery(config);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
