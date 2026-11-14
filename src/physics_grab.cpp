#include "physics_grab.hpp"
#include "physics_prop.hpp"
#include "physics_world.hpp"
#include <box3d/box3d.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>

namespace viewer {
PhysicsGrab::PhysicsGrab(const PhysicsProp& prop, glm::vec3 localPoint, float maxForce)
    : world_(prop.world_), prop_(prop.body()), maxTorque_(maxForce * .2f), localPoint_(localPoint) {
    world_->resumeCraftingProp(prop_);
    const auto initialRotation = b3Body_GetRotation(prop_);
    rotation_ = {initialRotation.s, initialRotation.v.x, initialRotation.v.y, initialRotation.v.z};
    const auto point = prop.pointState(localPoint).point;
    if (!std::isfinite(maxForce) || maxForce <= 0) throw std::invalid_argument("Invalid grab force");
    auto anchor = b3DefaultBodyDef();
    anchor.position = {point.x,point.y,point.z};
    anchor_ = b3CreateBody(world_->id(),&anchor);
    try {
        auto joint = b3DefaultMotorJointDef();
        joint.base.bodyIdA = anchor_;
        joint.base.bodyIdB = prop_;
        joint.base.localFrameB.p = {localPoint.x,localPoint.y,localPoint.z};
        joint.linearHertz = 4;
        joint.linearDampingRatio = 1; // Critical damping, solved at every physics substep.
        joint.maxSpringForce = maxForce;
        joint.maxVelocityTorque = maxForce*.02f; // Bounded hand friction; no orientation spring.
        joint_ = b3CreateMotorJoint(world_->id(),&joint);
        if (!b3Joint_IsValid(joint_)) throw std::runtime_error("Cannot create grab joint");
        world_->beginGrab(prop_);
        float loadMass = 0;
        for (const auto body : connectedBodies()) {
            world_->resumeCraftingProp(body);
            loadMass += b3Body_GetMass(body);
        }
        // The solver sees only the clicked body's mass. Scale stiffness and
        // damping to carry its connected load without changing the force cap.
        if (const float mass = prop.mass(); mass > 0) {
            const float scale = std::sqrt(std::max(1.f, loadMass / mass));
            b3MotorJoint_SetLinearHertz(joint_, 4 * scale);
            b3MotorJoint_SetLinearDampingRatio(joint_, scale);
        }
        b3Joint_WakeBodies(joint_);
    } catch (...) {
        if (b3Body_IsValid(anchor_)) b3DestroyBody(anchor_);
        throw;
    }
}
PhysicsGrab::~PhysicsGrab() {
    if (crafting_) world_->endCraftingHold(prop_);
    world_->endGrab(prop_);
    // Destroying either attached body also destroys the joint.
    if (b3Body_IsValid(anchor_)) b3DestroyBody(anchor_);
}
bool PhysicsGrab::valid() const { return b3Joint_IsValid(joint_); }
std::vector<b3BodyId> PhysicsGrab::connectedBodies() const {
    if (!b3Body_IsValid(prop_)) return {};
    std::vector<b3BodyId> bodies{prop_};
    std::unordered_set<std::uint64_t> visited{b3StoreBodyId(prop_)};
    for (std::size_t index = 0; index < bodies.size(); ++index) {
        std::vector<b3JointId> joints(static_cast<std::size_t>(b3Body_GetJointCount(bodies[index])));
        const int count = b3Body_GetJoints(bodies[index], joints.data(), static_cast<int>(joints.size()));
        for (int j = 0; j < count; ++j) {
            const auto joint = joints[static_cast<std::size_t>(j)];
            if (b3Joint_GetType(joint) == b3_motorJoint) continue;
            const auto a = b3Joint_GetBodyA(joint), b = b3Joint_GetBodyB(joint);
            const auto other = B3_ID_EQUALS(a, bodies[index]) ? b : a;
            if (b3Body_GetType(other) != b3_dynamicBody && !world_->isCraftingHeld(other)) continue;
            if (visited.insert(b3StoreBodyId(other)).second) bodies.push_back(other);
        }
    }
    return bodies;
}
void PhysicsGrab::setTarget(glm::vec3 point) {
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
        throw std::invalid_argument("Invalid grab target");
    if (!valid()) return;
    if (crafting_) {
        const auto center = point - rotation_ * localPoint_;
        b3Body_SetTransform(prop_, {center.x,center.y,center.z}, {{rotation_.x,rotation_.y,rotation_.z},rotation_.w});
        b3Body_SetLinearVelocity(prop_, b3Vec3_zero);
        b3Body_SetAngularVelocity(prop_, b3Vec3_zero);
        return;
    }
    b3Body_SetTransform(anchor_,{point.x,point.y,point.z},{{rotation_.x,rotation_.y,rotation_.z},rotation_.w});
    b3Joint_WakeBodies(joint_);
}
glm::quat PhysicsGrab::rotation() const {
    if (!valid()) return glm::quat(1, 0, 0, 0);
    const auto rotation = b3Body_GetRotation(prop_);
    return {rotation.s, rotation.v.x, rotation.v.y, rotation.v.z};
}
void PhysicsGrab::setRotationTarget(glm::quat rotation) {
    if (!std::isfinite(rotation.x) || !std::isfinite(rotation.y) || !std::isfinite(rotation.z) ||
        !std::isfinite(rotation.w) || glm::length(rotation) < 1e-6f)
        throw std::invalid_argument("Invalid grab rotation");
    if (!valid()) return;
    rotation_ = glm::normalize(rotation);
    if (crafting_) return;
    b3MotorJoint_SetAngularHertz(joint_, 4);
    b3MotorJoint_SetAngularDampingRatio(joint_, 1);
    b3MotorJoint_SetMaxSpringTorque(joint_, maxTorque_);
    const auto point = b3Body_GetPosition(anchor_);
    b3Body_SetTransform(anchor_, point, {{rotation_.x,rotation_.y,rotation_.z},rotation_.w});
    b3Joint_WakeBodies(joint_);
}
void PhysicsGrab::setCraftingMode(bool enabled) {
    if (crafting_ == enabled || !valid()) return;
    if (enabled) {
        const auto q = b3Body_GetRotation(prop_);
        rotation_ = {q.s,q.v.x,q.v.y,q.v.z};
        world_->beginCraftingHold(prop_);
    } else world_->endCraftingHold(prop_);
    crafting_ = enabled;
}
void PhysicsGrab::park() { if (crafting_ && valid()) world_->parkCraftingProp(prop_); }
void PhysicsGrab::resume() { world_->resumeCraftingProp(prop_); }
} // namespace viewer
