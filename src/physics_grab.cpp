#include "physics_grab.hpp"
#include "physics_prop.hpp"
#include "physics_world.hpp"
#include <box3d/box3d.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>

namespace viewer {
PhysicsGrab::PhysicsGrab(const PhysicsProp& prop, glm::vec3 localPoint, float maxForce, bool crafting)
    : world_(prop.world_), prop_(prop.body()), baseForce_(maxForce), maxTorque_(maxForce * .2f), localPoint_(localPoint) {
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
        world_->beginGrab(prop_,crafting);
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
        setCraftingMode(crafting);
    } catch (...) {
        if (b3Body_IsValid(anchor_)) b3DestroyBody(anchor_);
        throw;
    }
}
PhysicsGrab::~PhysicsGrab() {
    for (const auto body : craftingBodies_) world_->endCraftingHold(body);
    world_->endGrab(prop_);
    // Destroying either attached body also destroys the joint.
    if (b3Body_IsValid(anchor_)) b3DestroyBody(anchor_);
}
bool PhysicsGrab::valid() const { return b3Joint_IsValid(joint_); }
void PhysicsGrab::setStrength(float lift, float turn) {
    if (!(lift > 0 && lift <= 1 && turn > 0 && turn <= 1)) throw std::invalid_argument("Invalid grip strength");
    if (!valid() || crafting_) return;
    const float force = baseForce_ * lift;
    const float torque = baseForce_ * .2f * turn;
    if (force == b3MotorJoint_GetMaxSpringForce(joint_) && torque == maxTorque_) return;
    b3MotorJoint_SetMaxSpringForce(joint_, force);
    b3MotorJoint_SetMaxVelocityTorque(joint_, force * .02f);
    maxTorque_ = torque;
    if (rotating_) {
        b3MotorJoint_SetMaxSpringTorque(joint_, torque);
        for (const auto& entry : rotationJoints_)
            if (b3Joint_IsValid(entry.joint)) b3MotorJoint_SetMaxSpringTorque(entry.joint, torque);
    }
    b3Joint_WakeBodies(joint_);
}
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
void PhysicsGrab::refreshCraftingBodies() {
    const auto bodies = connectedBodies();
    const auto contains = [](const auto& list, b3BodyId body) {
        return std::any_of(list.begin(), list.end(), [&](b3BodyId candidate) { return B3_ID_EQUALS(candidate, body); });
    };
    for (const auto body : craftingBodies_) if (!contains(bodies, body)) world_->endCraftingHold(body);
    for (const auto body : bodies) if (!contains(craftingBodies_, body)) {
        world_->resumeCraftingProp(body);
        world_->beginCraftingHold(body);
    }
    craftingBodies_ = bodies;
}
void PhysicsGrab::refreshRotationJoints() {
    const auto bodies = connectedBodies();
    for (auto it = rotationJoints_.begin(); it != rotationJoints_.end();) {
        const bool connected = std::any_of(bodies.begin(), bodies.end(), [&](b3BodyId body) { return B3_ID_EQUALS(body,it->body); });
        if (connected && b3Joint_IsValid(it->joint)) { ++it; continue; }
        if (b3Joint_IsValid(it->joint)) b3DestroyJoint(it->joint, true);
        it = rotationJoints_.erase(it);
    }
    const auto root = b3Body_GetRotation(prop_);
    const glm::quat rootRotation{root.s, root.v.x, root.v.y, root.v.z};
    for (const auto body : bodies) {
        if (B3_ID_EQUALS(body, prop_) || std::any_of(rotationJoints_.begin(), rotationJoints_.end(),
                [&](const auto& joint) { return B3_ID_EQUALS(body,joint.body); })) continue;
        const auto q = b3Body_GetRotation(body);
        const auto frame = glm::conjugate(glm::quat(q.s,q.v.x,q.v.y,q.v.z)) * rootRotation;
        auto definition = b3DefaultMotorJointDef();
        definition.base.bodyIdA = anchor_; definition.base.bodyIdB = body;
        definition.base.localFrameB.q = {{frame.x,frame.y,frame.z},frame.w};
        definition.maxSpringForce = 0; definition.maxVelocityForce = 0;
        definition.angularHertz = 4; definition.angularDampingRatio = 1;
        definition.maxSpringTorque = maxTorque_;
        const auto joint = b3CreateMotorJoint(world_->id(), &definition);
        if (!b3Joint_IsValid(joint)) throw std::runtime_error("Cannot create connected prop rotation joint");
        rotationJoints_.push_back({body,joint});
    }
}
void PhysicsGrab::setTarget(glm::vec3 point) {
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
        throw std::invalid_argument("Invalid grab target");
    if (!valid()) return;
    const auto* limits = world_->mapLimits();
    if (limits) point = limits->constrain(point);
    if (crafting_) {
        refreshCraftingBodies();
        const auto center = point - rotation_ * localPoint_;
        const auto old = b3Body_GetPosition(prop_);
        const auto delta = rotation_ * glm::conjugate(rotation());
        glm::vec2 low(point.x, point.z), high = low;
        for (const auto body : craftingBodies_) {
            const auto p = b3Body_GetPosition(body);
            const auto q = b3Body_GetRotation(body);
            const auto position = center + delta * glm::vec3(p.x-old.x,p.y-old.y,p.z-old.z);
            const auto orientation = glm::normalize(delta * glm::quat(q.s,q.v.x,q.v.y,q.v.z));
            b3Body_SetTransform(body, {position.x,position.y,position.z}, {{orientation.x,orientation.y,orientation.z},orientation.w});
            b3Body_SetLinearVelocity(body, b3Vec3_zero);
            b3Body_SetAngularVelocity(body, b3Vec3_zero);
            if (limits) {
                const auto box = b3Body_ComputeAABB(body);
                low = glm::min(low, glm::vec2(box.lowerBound.x, box.lowerBound.z));
                high = glm::max(high, glm::vec2(box.upperBound.x, box.upperBound.z));
            }
        }
        // Crafting poses bypass contact response. Move the entire connected
        // assembly by one translation so joints keep their relative poses.
        if (limits) {
            const auto shift = limits->correction(low, high);
            if (shift == glm::vec3(0)) return;
            for (const auto body : craftingBodies_) {
                auto pose = b3Body_GetTransform(body);
                pose.p.x += shift.x;
                pose.p.z += shift.z;
                b3Body_SetTransform(body, pose.p, pose.q);
            }
        }
        return;
    }
    if (rotating_) refreshRotationJoints();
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
    rotating_ = true;
    refreshRotationJoints();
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
        refreshCraftingBodies();
    } else {
        for (const auto body : craftingBodies_) world_->endCraftingHold(body);
        craftingBodies_.clear();
    }
    crafting_ = enabled;
}
void PhysicsGrab::park() {
    if (!crafting_ || !valid()) return;
    refreshCraftingBodies();
    for (const auto body : craftingBodies_) world_->parkCraftingProp(body);
}
void PhysicsGrab::resume() { for (const auto body : connectedBodies()) world_->resumeCraftingProp(body); }
} // namespace viewer
