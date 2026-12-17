#include "vehicle_physics.hpp"
#include "vehicle_steering.hpp"
#include "vehicle_suspension.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
namespace {
glm::vec3 position(b3BodyId body) {
    const auto p = b3Body_GetPosition(body);
    return {p.x, p.y, p.z};
}
glm::quat rotation(b3BodyId body) {
    const auto q = b3Body_GetRotation(body);
    return {q.s, q.v.x, q.v.y, q.v.z};
}
b3Vec3 vector(glm::vec3 v) { return {v.x, v.y, v.z}; }
// Chassis-local meters. The lower box reaches the neutral tire support plane;
// the narrower cabin leaves the hood and trunk below the roof line.
constexpr glm::vec3 lowerCenter(0, -.18f, 0), lowerHalf(.85f, .5f, 1.8f);
constexpr glm::vec3 cabinCenter(0, .60f, .10f), cabinHalf(.72f, .28f, 1.05f);
glm::vec3 bodyScale(const VehicleConfig& config) {
    auto dimensions = config.dimensions;
    dimensions.x = config.bodyWidth.value_or(dimensions.x);
    return dimensions / glm::vec3(1.7f, 1.56f, 3.6f);
}
glm::vec3 fittedCenter(glm::vec3 center, const VehicleConfig& config) {
    // Scale about the tire support plane so every type keeps the same pivot.
    return (center + glm::vec3(0, vehiclePivotHeight, 0)) * bodyScale(config) - glm::vec3(0, vehiclePivotHeight, 0);
}
glm::vec3 activeHalf(const VehicleConfig& config) {
    auto half = glm::vec3(.85f, .325f, 1.8f) * bodyScale(config);
    if (config.chassisHalfHeight) half.y = *config.chassisHalfHeight;
    return half;
}
glm::vec3 cabinPosition(const VehicleConfig& config) {
    return config.cabin ? config.cabin->center : fittedCenter(cabinCenter, config);
}
glm::vec3 cabinSize(const VehicleConfig& config) {
    return config.cabin ? config.cabin->halfExtents : cabinHalf * bodyScale(config);
}
}
VehiclePhysics::VehiclePhysics(PhysicsWorld& w, const VehicleConfig& c, glm::vec3 center, glm::quat orientation)
    : world(w), config(c) {
    const auto q = glm::normalize(orientation);
    auto definition = b3DefaultBodyDef();
    definition.position = {center.x, center.y, center.z};
    definition.rotation = {{q.x, q.y, q.z}, q.w};
    body = b3CreateBody(world.id(), &definition);
    world.trackBodyMotion(body, revision);
    replaceBoxes(false);
    const auto axle = glm::angleAxis(-glm::half_pi<float>(), glm::vec3(0, 0, 1));
    for (std::size_t i = 0; i < 4; ++i)
        storedWheels[i] = glm::translate(glm::mat4(1), center + q * config.wheels[i]) * glm::mat4_cast(q * axle);
}
VehiclePhysics::~VehiclePhysics() {
    destroyWheels();
    if (b3Body_IsValid(body)) {
        world.untrackBodyMotion(body);
        b3DestroyBody(body);
    }
}
void VehiclePhysics::destroyWheels() {
    // Destroying a wheel also destroys its suspension joint.
    for (auto& wheel : wheels) if (b3Body_IsValid(wheel)) {
        world.untrackBodyMotion(wheel);
        b3DestroyBody(wheel);
        wheel = {};
    }
    joints = {}; tireShapes = {}; traction = {};
}
void VehiclePhysics::replaceBoxes(bool active) {
    for (auto& box : boxes) if (b3Shape_IsValid(box)) {
        b3DestroyShape(box, false);
        box = {};
    }
    auto shape = b3DefaultShapeDef();
    shape.filter.categoryBits = vehicleBodyCategory;
    shape.filter.maskBits = ~ragdollFloorCategory;
    shape.filter.groupIndex = world.allocateCollisionGroup();
    shape.baseMaterial.friction = .4f;
    const auto scale = bodyScale(config);
    if (active) {
        const auto half = activeHalf(config);
        shape.density = (config.weightKg - 4 * config.wheelMassKg) / (8 * half.x * half.y * half.z);
        const auto hull = b3MakeBoxHull(half.x, half.y, half.z);
        boxes[0] = b3CreateHullShape(body, &shape, &hull.base);
        // The cabin participates in contacts without changing the tuned chassis
        // mass/inertia or the suspension's weight budget.
        shape.density = 0;
        const auto size = cabinSize(config);
        const auto cabin = b3MakeOffsetBoxHull(size.x, size.y, size.z, vector(cabinPosition(config)));
        boxes[1] = b3CreateHullShape(body, &shape, &cabin.base);
        // COM controls physical weight transfer; keep all chassis tilt unconstrained.
        auto mass = b3Body_GetMassData(body);
        mass.center = vector(vehicleChassisCenterOfMass(config));
        b3Body_SetMassData(body, mass);
    } else {
        const auto lowerSize = lowerHalf * scale, size = cabinSize(config);
        const auto lower = b3MakeOffsetBoxHull(lowerSize.x, lowerSize.y, lowerSize.z, vector(fittedCenter(lowerCenter,config)));
        const auto cabin = b3MakeOffsetBoxHull(size.x, size.y, size.z, vector(cabinPosition(config)));
        boxes[0] = b3CreateHullShape(body, &shape, &lower.base);
        boxes[1] = b3CreateHullShape(body, &shape, &cabin.base);
    }
}
void VehiclePhysics::activate(const b3HullData* tire) {
    if (detailed) return;
    b3Body_SetType(body, b3_dynamicBody);
    b3Body_SetBullet(body, true);
    b3Body_SetAngularDamping(body, .15f);
    b3Body_SetLinearDamping(body, 0);
    replaceBoxes(true);
    auto shape = b3DefaultShapeDef();
    shape.filter = b3Shape_GetFilter(boxes[0]);
    shape.density = config.wheelMassKg / (3.14159265f * config.tireRadius * config.tireRadius * config.tireWidth);
    shape.baseMaterial.friction = rollingTireFriction;
    auto wheelDefinition = b3DefaultBodyDef();
    wheelDefinition.type = b3_dynamicBody;
    wheelDefinition.isBullet = true;
    wheelDefinition.linearDamping = 0;
    wheelDefinition.allowFastRotation = true;
    wheelDefinition.angularDamping = 0;
    const auto axle = glm::angleAxis(-glm::half_pi<float>(), glm::vec3(0, 0, 1));
    const float gravity = std::abs(b3World_GetGravity(world.id()).y);
    for (std::size_t i = 0; i < 4; ++i) {
        const auto p = glm::vec3(storedWheels[i][3]);
        const auto wheelQ = glm::quat_cast(glm::mat3(storedWheels[i]));
        wheelDefinition.position = {p.x, p.y, p.z};
        wheelDefinition.rotation = {{wheelQ.x, wheelQ.y, wheelQ.z}, wheelQ.w};
        wheels[i] = b3CreateBody(world.id(), &wheelDefinition);
        world.trackBodyMotion(wheels[i], revision);
        tireShapes[i] = b3CreateHullShape(wheels[i], &shape, tire);
        b3Shape_SetTireAxle(tireShapes[i], {0, 1, 0});
        auto joint = b3DefaultWheelJointDef();
        joint.base.bodyIdA = body;
        joint.base.bodyIdB = wheels[i];
        configureVehicleSuspension(joint, config, b3Body_GetMassData(body), i, gravity);
        // Joint X = suspension up, Z = axle right, Y = car forward (+Z).
        const auto frame = glm::quat_cast(glm::mat3({0, 1, 0}, {0, 0, 1}, {1, 0, 0}));
        const auto localB = glm::conjugate(axle) * frame;
        joint.base.localFrameA.q = {{frame.x, frame.y, frame.z}, frame.w};
        joint.base.localFrameB.q = {{localB.x, localB.y, localB.z}, localB.w};
        joint.enableSteering = i < 2;
        // A compliant steering joint and rigid tire contacts can feed yaw
        // oscillation back into each other. Hold the commanded lock firmly
        // against contact torque. Large loaded truck tires need more torque
        // than the road-car baseline to swivel while stationary.
        joint.steeringHertz = 90; joint.steeringDampingRatio = 1;
        joint.maxSteeringTorque = std::max(1800.f, vehicleWheelSupportMass(config, i) * gravity * config.tireRadius);
        joint.enableSteeringLimit = true;
        joint.lowerSteeringLimit = -maxVehicleWheelSteeringAngle;
        joint.upperSteeringLimit = maxVehicleWheelSteeringAngle;
        joint.enableSpinMotor = true;
        joints[i] = b3CreateWheelJoint(world.id(), &joint);
    }
    detailed = true;
    replicatedVelocity = {};
    settlingSeconds = 0;
    ++revision;
}
void VehiclePhysics::park() {
    if (!detailed) return;
    storedWheels = pose(0).wheels;
    destroyWheels();
    b3Body_SetLinearVelocity(body, b3Vec3_zero);
    b3Body_SetAngularVelocity(body, b3Vec3_zero);
    b3Body_SetType(body, b3_staticBody);
    b3Body_SetBullet(body, false);
    replaceBoxes(false);
    detailed = false;
    replicatedVelocity = {};
    throttle = steering = steeringAngle = 0;
    powertrain = {};
    brake = true;
    settlingSeconds = 0;
    ++revision;
}
VehiclePose VehiclePhysics::pose(std::size_t index) const {
    VehiclePose result{{index, position(body), activeHalf(config), rotation(body)}, storedWheels,
                       brakeLights, reverseLights};
    if (detailed) for (std::size_t i = 0; i < 4; ++i)
        result.wheels[i] = glm::translate(glm::mat4(1), position(wheels[i])) * glm::mat4_cast(rotation(wheels[i]));
    return result;
}
BoxPose VehiclePhysics::collider(std::size_t index, std::size_t part) const {
    const auto q = rotation(body);
    if (detailed && part == 0) return {index, position(body), activeHalf(config), q};
    return {index, position(body) + q * (part == 0 ? fittedCenter(lowerCenter,config) : cabinPosition(config)),
            part == 0 ? lowerHalf * bodyScale(config) : cabinSize(config), q};
}
void VehiclePhysics::setLights(bool braking, bool reversing) {
    if (brakeLights == braking && reverseLights == reversing) return;
    brakeLights = braking;
    reverseLights = reversing;
    ++revision;
}
void VehiclePhysics::setPose(const VehiclePose& pose, glm::vec3 velocity) {
    const auto valid = [](glm::vec3 p, glm::quat q) {
        return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
            std::isfinite(glm::length(q)) && std::abs(glm::length(q) - 1) < .001f;
    };
    if (!valid(pose.chassis.center, pose.chassis.rotation) || !valid(velocity, glm::quat(1, 0, 0, 0)))
        throw std::invalid_argument("Invalid replicated vehicle pose");
    for (const auto& wheel : pose.wheels) if (!valid(glm::vec3(wheel[3]), glm::quat_cast(glm::mat3(wheel))))
        throw std::invalid_argument("Invalid replicated wheel pose");
    const auto set = [&](b3BodyId target, glm::vec3 p, glm::quat q) {
        if (position(target) != p || rotation(target) != q) {
            b3Body_SetTransform(target, {p.x, p.y, p.z}, {{q.x, q.y, q.z}, q.w});
            ++revision;
        }
        if (detailed) {
            b3Body_SetLinearVelocity(target, vector(velocity));
            b3Body_SetAngularVelocity(target, b3Vec3_zero);
        }
    };
    set(body, pose.chassis.center, pose.chassis.rotation);
    for (std::size_t i = 0; i < 4; ++i) {
        if (detailed) set(wheels[i], glm::vec3(pose.wheels[i][3]), glm::quat_cast(glm::mat3(pose.wheels[i])));
        else if (storedWheels[i] != pose.wheels[i]) ++revision;
    }
    storedWheels = pose.wheels;
    replicatedVelocity = velocity;
    setLights(pose.brakeLights, pose.reverseLights);
}
std::optional<b3AABB> VehiclePhysics::sweptBounds(float seconds) const {
    const auto bounds = b3Body_ComputeAABB(body);
    auto minimum = glm::vec3(bounds.lowerBound.x, bounds.lowerBound.y, bounds.lowerBound.z);
    auto maximum = glm::vec3(bounds.upperBound.x, bounds.upperBound.y, bounds.upperBound.z);
    const auto velocity = b3Body_GetLinearVelocity(body);
    const glm::vec3 travel = glm::vec3(velocity.x, velocity.y, velocity.z) * seconds;
    auto lowerTravel = glm::min(travel, glm::vec3(0));
    auto upperTravel = glm::max(travel, glm::vec3(0));
    for (const auto wheel : wheels) {
        const auto box = b3Body_ComputeAABB(wheel);
        minimum = glm::min(minimum, glm::vec3(box.lowerBound.x, box.lowerBound.y, box.lowerBound.z));
        maximum = glm::max(maximum, glm::vec3(box.upperBound.x, box.upperBound.y, box.upperBound.z));
        const auto v = b3Body_GetLinearVelocity(wheel);
        const auto displacement = glm::vec3(v.x, v.y, v.z) * seconds;
        lowerTravel = glm::min(lowerTravel, displacement);
        upperTravel = glm::max(upperTravel, displacement);
    }
    const auto massCenter = b3Body_GetWorldCenter(body);
    const glm::vec3 center(massCenter.x, massCenter.y, massCenter.z);
    const float radius = glm::length(glm::max(glm::abs(minimum - center), glm::abs(maximum - center)));
    const auto omega = b3Body_GetAngularVelocity(body);
    const float angularTravel = radius * std::min(2.f, glm::length(glm::vec3(omega.x, omega.y, omega.z)) * seconds);
    // A driver applying throttle may already be against a static bumper. Wake
    // that target even at zero speed, before the solver cancels the drive force.
    if (glm::length(upperTravel - lowerTravel) + angularTravel < .001f && (brake || throttle == 0)) return {};
    // Ten centimetres covers small acceleration and contact tolerances. The
    // angular arc bound also covers turns between the two endpoint poses.
    const glm::vec3 padding(.1f + angularTravel);
    return b3AABB{vector(minimum + lowerTravel - padding), vector(maximum + upperTravel + padding)};
}
bool VehiclePhysics::canPark(float seconds) {
    if (driven) { settlingSeconds = 0; return false; }
    const auto v = b3Body_GetLinearVelocity(body), w = b3Body_GetAngularVelocity(body);
    const bool quiet = glm::length(glm::vec3(v.x, v.y, v.z)) < .15f && glm::length(glm::vec3(w.x, w.y, w.z)) < .15f;
    bool supported = !b3Body_IsAwake(body);
    if (quiet && !supported) {
        int grounded = 0;
        for (const auto& wheel : traction) grounded += wheel.motion != WheelMotion::Airborne;
        supported = grounded >= 2;
    }
    settlingSeconds = quiet && supported ? settlingSeconds + seconds : 0;
    return settlingSeconds >= .5f;
}
} // namespace viewer
