#include "vehicle_physics.hpp"
#include "affine_transform.hpp"
#include "vehicle_collision.hpp"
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
b3Quat quaternion(glm::quat q) { return {{q.x,q.y,q.z},q.w}; }
// Joint X is suspension up and Z is the spin axis across the chassis.
const auto jointFrame = glm::quat_cast(glm::mat3({0,1,0}, {0,0,1}, {1,0,0}));
// Split the rear station's original unsprung mass between the sliding carrier
// and its two rotating wheels. Neither payload nor chassis mass changes.
constexpr float carrierFraction = 1.f / 3.f;
// Retain the original tuned mass distribution independently of contact geometry.
glm::vec3 bodyScale(const VehicleConfig& config) {
    auto dimensions = config.dimensions;
    dimensions.x = config.bodyWidth.value_or(dimensions.x);
    return dimensions / glm::vec3(1.7f, 1.56f, 3.6f);
}
glm::vec3 inertiaHalfExtents(const VehicleConfig& config) {
    auto half = glm::vec3(.85f, .325f, 1.8f) * bodyScale(config);
    if (config.chassisHalfHeight) half.y = *config.chassisHalfHeight;
    return half;
}

}
VehiclePhysics::VehiclePhysics(PhysicsWorld& w, const VehicleConfig& c, const VehicleCollision& fit,
                               glm::vec3 center, glm::quat orientation)
    : world(w), config(c), collision(fit) {
    const auto q = glm::normalize(orientation);
    auto definition = b3DefaultBodyDef();
    definition.position = {center.x, center.y, center.z};
    definition.rotation = {{q.x, q.y, q.z}, q.w};
    body = b3CreateBody(world.id(), &definition);
    world.trackBodyMotion(body, revision);
    auto shape = b3DefaultShapeDef();
    shape.filter.categoryBits = vehicleBodyCategory;
    shape.filter.maskBits = ~ragdollFloorCategory;
    shape.filter.groupIndex = world.allocateCollisionGroup();
    filter = shape.filter;
    shape.baseMaterial.friction = .4f;
    shape.density = 0.f;
    shape.enableHitEvents=!collision.panels.areas.empty();
    shape.userData=this; // Stable until the chassis hulls are destroyed.
    for (const auto& part : collision.body) {
        const auto id = b3CreateHullShape(body,&shape,part.hull.get());
        if (part.enclosesCabin) cabinSolids.push_back(id);
    }
    attachParkedTires();
    const auto axle = glm::angleAxis(-glm::half_pi<float>(), glm::vec3(0, 0, 1));
    for (std::size_t i = 0; i < 4; ++i)
        storedWheels[i] = poseTransform(center + q * config.wheels[i], q * axle);
}
VehiclePhysics::~VehiclePhysics() {
    destroyWheels();
    if (b3Body_IsValid(body)) {
        world.untrackBodyMotion(body);
        b3DestroyBody(body);
    }
}
void VehiclePhysics::destroyWheels() {
    // Removing the rolling bodies and any carriers removes their joints.
    const auto destroy = [&](b3BodyId& id) {
        if (!b3Body_IsValid(id)) return;
        world.untrackBodyMotion(id);
        b3DestroyBody(id);
        id = {};
    };
    for (auto& wheel : wheels) destroy(wheel);
    for (auto& bogie : bogies) destroy(bogie);
    joints = {}; tireShapes = {}; traction = {};
}
void VehiclePhysics::attachParkedTires() {
    auto shape = b3DefaultShapeDef();
    shape.filter = filter;
    shape.density = 0.f;
    shape.baseMaterial.friction = rollingTireFriction;
    parkedAxles.fill({1,0,0});
    for (std::size_t i=0; i<collision.tires.size(); ++i)
        parkedTires[i] = b3CreateHullShape(body,&shape,collision.tires[i].parked.get());
}

void VehiclePhysics::fitParkedTires(glm::vec3 center, glm::quat orientation) {
    // Replicas and settled cars keep one compound body. Follow compression
    // and steering in chassis space, ignoring spin and sub-centimeter jitter.
    const auto inverse = glm::conjugate(orientation);
    for (std::size_t i=0; i<collision.tires.size(); ++i) {
        const auto& tire = collision.tires[i];
        const auto& pose = storedWheels[tire.suspension];
        const auto p = inverse * (glm::vec3(pose[3])-center) + glm::vec3(0,0,tire.offsetZ);
        const auto axis = (inverse * glm::normalize(glm::quat_cast(glm::mat3(pose)))) * glm::vec3(0,1,0);
        const auto old = b3Shape_GetHull(parkedTires[i])->center;
        if (glm::distance(p,glm::vec3(old.x,old.y,old.z)) < .005f &&
            glm::distance(axis,parkedAxles[i]) * config.tireRadius < .005f) continue;
        const glm::quat q(glm::vec3(0,1,0),axis);
        auto* hull = b3CloneAndTransformHull(collision.tire.get(),{vector(p),quaternion(q)},{1,1,1});
        if (!hull) throw std::runtime_error("Cannot fit parked tire");
        b3Shape_SetHull(parkedTires[i],hull);
        b3DestroyHull(hull);
        parkedAxles[i] = axis;
    }
}

void VehiclePhysics::createBogie(std::size_t station, float gravity) {
    // Keep the two hubs separated along chassis Z as the tires spin. The
    // carrier only moves vertically and has no solid between the two wheels.
    auto def = b3DefaultBodyDef();
    def.type = b3_dynamicBody;
    def.position = vector(glm::vec3(storedWheels[station][3]));
    def.rotation = b3Body_GetRotation(body);
    auto& carrier = bogies[station-2];
    carrier = b3CreateBody(world.id(), &def);
    world.trackBodyMotion(carrier, revision);
    const float mass = config.wheelMassKg * carrierFraction;
    const float span = std::abs(collision.tires[station].offsetZ);
    const auto beam = b3MakeBoxHull(.5f*config.tireWidth,.15f,span);
    b3Body_SetMassData(carrier,b3ComputeHullMass(&beam.base,mass/beam.base.volume));

    auto suspension = b3DefaultWheelJointDef();
    configureVehicleSuspension(suspension, config, b3Body_GetMassData(body), station, gravity, mass);
    auto slide = b3DefaultPrismaticJointDef();
    slide.base.bodyIdA = body;
    slide.base.bodyIdB = carrier;
    slide.base.localFrameA.p = suspension.base.localFrameA.p;
    slide.base.localFrameA.q = slide.base.localFrameB.q = quaternion(jointFrame);
    slide.enableSpring = true;
    slide.hertz = suspension.suspensionHertz;
    slide.dampingRatio = suspension.suspensionDampingRatio;
    slide.enableLimit = true;
    slide.lowerTranslation = suspension.lowerSuspensionLimit;
    slide.upperTranslation = suspension.upperSuspensionLimit;
    b3CreatePrismaticJoint(world.id(), &slide);
}
void VehiclePhysics::activate() {
    if (detailed) return;
    for (auto& shape : parkedTires) if (b3Shape_IsValid(shape)) {
        b3DestroyShape(shape,false);
        shape = {};
    }
    b3Body_SetType(body, b3_dynamicBody);
    b3Body_SetBullet(body, true);
    // Only the chassis has shapes here. Wheel and suspension hits are excluded.
    b3Body_EnableHitEvents(body, true);
    b3Body_SetAngularDamping(body, .15f);
    b3Body_SetLinearDamping(body, 0);
    const auto half = inertiaHalfExtents(config);
    const auto inertiaHull = b3MakeBoxHull(half.x,half.y,half.z);
    const float density = (config.weightKg - 4*config.wheelMassKg)/(8*half.x*half.y*half.z);
    auto mass = b3ComputeHullMass(&inertiaHull.base,density);
    mass.center = vector(vehicleChassisCenterOfMass(config));
    b3Body_SetMassData(body,mass);
    auto shape = b3DefaultShapeDef();
    shape.filter = filter;
    const float densityPerWheel = config.wheelMassKg / collision.tire->volume;
    shape.baseMaterial.friction = rollingTireFriction;
    auto wheelDefinition = b3DefaultBodyDef();
    wheelDefinition.type = b3_dynamicBody;
    wheelDefinition.isBullet = true;
    wheelDefinition.linearDamping = 0;
    wheelDefinition.allowFastRotation = true;
    wheelDefinition.angularDamping = 0;
    const auto axle = glm::angleAxis(-glm::half_pi<float>(), glm::vec3(0, 0, 1));
    const float gravity = std::abs(b3World_GetGravity(world.id()).y);
    const auto localB = glm::conjugate(axle) * jointFrame;
    const auto orientation = rotation(body);
    for (std::size_t i = 0; i < collision.tires.size(); ++i) {
        const auto& tire = collision.tires[i];
        const auto& mount = storedWheels[tire.suspension];
        const auto p = glm::vec3(mount[3]) + orientation * glm::vec3(0,0,tire.offsetZ);
        const auto wheelQ = glm::quat_cast(glm::mat3(mount));
        wheelDefinition.position = {p.x, p.y, p.z};
        wheelDefinition.rotation = {{wheelQ.x, wheelQ.y, wheelQ.z}, wheelQ.w};
        wheels[i] = b3CreateBody(world.id(), &wheelDefinition);
        world.trackBodyMotion(wheels[i], revision);
        shape.density = densityPerWheel * tire.share() * (tire.offsetZ == 0 ? 1.f : 1-carrierFraction);
        tireShapes[i] = b3CreateHullShape(wheels[i], &shape, collision.tire.get());
        b3Shape_SetTireAxle(tireShapes[i], {0, 1, 0});
        if (tire.offsetZ != 0) {
            // The powertrain limits torque using one wheel's inertia per
            // station. Keep that inertia split between the two spinning
            // tires even though the carrier holds part of the linear mass.
            auto rolling = b3Body_GetMassData(wheels[i]);
            rolling.inertia = b3MulSM(1.f/(1-carrierFraction), rolling.inertia);
            b3Body_SetMassData(wheels[i], rolling);
            if (i == tire.suspension) createBogie(tire.suspension, gravity);
            auto hinge = b3DefaultRevoluteJointDef();
            hinge.base.bodyIdA = bogies[tire.suspension-2];
            hinge.base.bodyIdB = wheels[i];
            hinge.base.localFrameA.p = {0,0,tire.offsetZ};
            hinge.base.localFrameA.q = quaternion(jointFrame);
            hinge.base.localFrameB.q = quaternion(localB);
            hinge.enableMotor = true;
            joints[i] = b3CreateRevoluteJoint(world.id(), &hinge);
            continue;
        }
        auto joint = b3DefaultWheelJointDef();
        joint.base.bodyIdA = body;
        joint.base.bodyIdB = wheels[i];
        configureVehicleSuspension(joint, config, b3Body_GetMassData(body), i, gravity, config.wheelMassKg);
        joint.base.localFrameA.q = quaternion(jointFrame);
        joint.base.localFrameB.q = quaternion(localB);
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
    replicatedAngularVelocity = {};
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
    b3Body_EnableHitEvents(body, !collision.panels.areas.empty());
    attachParkedTires();
    fitParkedTires(position(body),rotation(body));
    detailed = false;
    replicatedVelocity = {};
    replicatedAngularVelocity = {};
    throttle = steering = steeringAngle = 0;
    powertrain = {};
    brake = true;
    settlingSeconds = 0;
    ++revision;
}
VehiclePose VehiclePhysics::pose(std::size_t index) const {
    VehiclePose result{{index, position(body), inertiaHalfExtents(config), rotation(body)}, storedWheels,
                       brakeLights, reverseLights, damage, water, panels};
    if (detailed) for (std::size_t i = 0; i < 4; ++i) {
        // The four published poses use the carrier center and the leading
        // tire's rotation for each tandem pair, as expected by the renderer.
        const auto anchor = collision.tires[i].offsetZ != 0 ? bogies[i-2] : wheels[i];
        result.wheels[i] = poseTransform(position(anchor), rotation(wheels[i]));
    }
    return result;
}
void VehiclePhysics::setLights(bool braking, bool reversing) {
    if (brakeLights == braking && reverseLights == reversing) return;
    brakeLights = braking;
    reverseLights = reversing;
    ++revision;
}
void VehiclePhysics::setPose(const VehiclePose& pose, glm::vec3 velocity, glm::vec3 angularVelocity) {
    const auto valid = [](glm::vec3 p, glm::quat q) {
        return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
            std::isfinite(glm::length(q)) && std::abs(glm::length(q) - 1) < .001f;
    };
    if (!(pose.water.fill >= 0 && pose.water.fill <= 1))
        throw std::invalid_argument("Invalid vehicle cabin fill");
    if (!valid(pose.chassis.center, pose.chassis.rotation) || !valid(velocity, glm::quat(1, 0, 0, 0)) ||
        !std::isfinite(glm::length(angularVelocity)))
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
            b3Body_SetAngularVelocity(target, vector(angularVelocity));
        }
    };
    set(body, pose.chassis.center, pose.chassis.rotation);
    if (detailed) {
        for (std::size_t i = 0; i < collision.tires.size(); ++i) {
            const auto& tire = collision.tires[i];
            const auto& mount = pose.wheels[tire.suspension];
            const auto center = glm::vec3(mount[3]);
            if (tire.offsetZ != 0 && i == tire.suspension)
                set(bogies[i-2], center, pose.chassis.rotation);
            set(wheels[i], center + pose.chassis.rotation * glm::vec3(0,0,tire.offsetZ),
                glm::quat_cast(glm::mat3(mount)));
        }
    } else if (storedWheels != pose.wheels) {
        ++revision;
    }
    storedWheels = pose.wheels;
    if (!detailed) fitParkedTires(pose.chassis.center,pose.chassis.rotation);
    replicatedVelocity = velocity;
    replicatedAngularVelocity = angularVelocity;
    setLights(pose.brakeLights, pose.reverseLights);
    setPanels(pose.panels);
    if (water.fill != pose.water.fill || water.stalled != pose.water.stalled) {
        water = pose.water;
        ++revision;
    }
    intakeSeconds = recoverySeconds = 0;
    if (damage.bits != pose.damage.bits) {
        damage = pose.damage;
        hotSeconds = 0;
        ++revision;
    }
}
bool vehicleSwipeContact(b3ShapeId a,b3ShapeId b,b3Pos point,b3Vec3,void*) {
    if (b3Shape_GetFilter(a).categoryBits==zombieAttackBodyCategory) std::swap(a,b);
    if (b3Shape_GetFilter(a).categoryBits!=vehicleBodyCategory ||
        b3Shape_GetFilter(b).categoryBits!=zombieAttackBodyCategory) return true;
    // Only the enclosing hulls carry a car pointer. Wheels and swung-out
    // panels keep their contacts. The solver may call this on worker threads.
    const auto* car=static_cast<const VehiclePhysics*>(b3Shape_GetUserData(a));
    if (!car || !car->panels.changed()) return true;
    const auto local=b3Body_GetLocalPoint(car->body,point);
    const glm::vec3 p(local.x,local.y,local.z);
    const auto& layout=car->collision.panels;
    for (const auto& area:layout.areas) {
        if (!vehicleGlass(area.part)) break;
        if (!area.contains(p,.02f)) continue;
        if (car->panels.brokenPane(area.part)) return false;
        if (!layout.posed(area,car->panels).contains(p,.02f)) return false;
    }
    return true;
}
VehiclePart VehiclePhysics::openPanel(b3ShapeId shape) const {
    for (std::size_t i=0; i<openPanels.size(); ++i)
        if (B3_ID_EQUALS(openPanels[i], shape)) return VehiclePart(i);
    return VehiclePart::None;
}
void VehiclePhysics::setPanels(const VehiclePanels& state) {
    if (panels==state) return;
    // The closed shell already supports walking. Only a swung-out leaf needs
    // a separate contact surface. Keep it on the chassis through parking,
    // replica corrections and driving, without changing suspension mass.
    bool hullsChanged = false;
    for (std::size_t i=0;i<openPanels.size();++i) {
        if (state.travel[i]==panels.travel[i]) continue;
        hullsChanged = true;
        auto& shape=openPanels[i];
        if (b3Shape_IsValid(shape)) b3DestroyShape(shape,false);
        shape={};
        if (!state.travel[i]) continue;
        const auto part=VehiclePart(i);
        const auto& layout=collision.panels;
        const VehiclePanelArea* leaf=nullptr;
        for (const auto& a:layout.areas)
            if (a.part==part && (!leaf || part==VehiclePart::Trunk)) leaf=&a;
        if (!leaf) continue;
        const auto area=layout.posed(*leaf,state);
        const auto axes=glm::mat3(glm::normalize(area.across),glm::normalize(area.up),area.normal());
        const auto hull=b3MakeTransformedBoxHull(.5f*glm::length(area.across),.5f*glm::length(area.up),.033f,
            {vector(area.point(.5f,.5f)),quaternion(glm::quat_cast(axes))});
        auto def=b3DefaultShapeDef();
        def.filter=filter;
        def.density=0;
        def.updateBodyMass=false;
        def.enableHitEvents=true;
        shape=b3CreateHullShape(body,&def,&hull.base);
    }
    // Box3D defers mass updates even for zero-density hulls. Refresh the
    // extents once, keeping the mass and inertia set by activate().
    if (detailed && hullsChanged)
        b3Body_SetMassData(body, b3Body_GetMassData(body));
    panels=state;
    ++revision;
}
std::optional<b3AABB> VehiclePhysics::sweptBounds(float seconds) const {
    const auto bounds = b3Body_ComputeAABB(body);
    auto minimum = glm::vec3(bounds.lowerBound.x, bounds.lowerBound.y, bounds.lowerBound.z);
    auto maximum = glm::vec3(bounds.upperBound.x, bounds.upperBound.y, bounds.upperBound.z);
    const auto velocity = b3Body_GetLinearVelocity(body);
    const glm::vec3 travel = glm::vec3(velocity.x, velocity.y, velocity.z) * seconds;
    auto lowerTravel = glm::min(travel, glm::vec3(0));
    auto upperTravel = glm::max(travel, glm::vec3(0));
    for (std::size_t i=0; i<collision.tires.size(); ++i) {
        const auto wheel = wheels[i];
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
std::array<WheelTraction, 4> VehiclePhysics::suspensionTraction() const {
    std::array<WheelTraction, 4> result{traction[0],traction[1],traction[2],traction[3]};
    for (std::size_t i = 4; i < collision.tires.size(); ++i) {
        auto& a = result[collision.tires[i].suspension];
        const auto& b = traction[i];
        if (b.motion == WheelMotion::Airborne) continue;
        if (a.motion == WheelMotion::Airborne) { a = b; continue; }
        a.normalForce += b.normalForce;
        const float weight = a.normalForce > 0 ? b.normalForce / a.normalForce : .5f;
        a.forwardSpeed = glm::mix(a.forwardSpeed,b.forwardSpeed,weight);
        a.longitudinalSlip = glm::mix(a.longitudinalSlip,b.longitudinalSlip,weight);
        a.lateralSlip = glm::mix(a.lateralSlip,b.lateralSlip,weight);
        a.friction = glm::mix(a.friction,b.friction,weight);
        a.lateralFriction = glm::mix(a.lateralFriction,b.lateralFriction,weight);
        a.longitudinalSliding |= b.longitudinalSliding;
        a.lateralSliding |= b.lateralSliding;
        if (b.motion == WheelMotion::Sliding) a.motion = b.motion;
    }
    return result;
}

bool VehiclePhysics::canPark(float seconds) {
    if (driven) { settlingSeconds = 0; return false; }
    const auto v = b3Body_GetLinearVelocity(body), w = b3Body_GetAngularVelocity(body);
    const bool quiet = glm::length(glm::vec3(v.x, v.y, v.z)) < .15f && glm::length(glm::vec3(w.x, w.y, w.z)) < .15f;
    bool supported = !b3Body_IsAwake(body);
    if (quiet && !supported) {
        int grounded = 0;
        for (const auto& wheel : suspensionTraction()) grounded += wheel.motion != WheelMotion::Airborne;
        supported = grounded >= 2;
    }
    settlingSeconds = quiet && supported ? settlingSeconds + seconds : 0;
    return settlingSeconds >= .5f;
}
} // namespace viewer
