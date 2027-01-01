#include "zombie_ragdoll.hpp"
#include "affine_transform.hpp"
#include "corpse_settling.hpp"
#include "water_forces.hpp"
#include "physics_impacts.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"
#include "zombie_detached_parts.hpp"

#include <box3d/box3d.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>

namespace viewer {
namespace {

constexpr float pi = 3.14159265358979323846f;

enum Part {
    pelvis,
    torso,
    head,
    upperArmLeft,
    lowerArmLeft,
    upperArmRight,
    lowerArmRight,
    upperLegLeft,
    lowerLegLeft,
    upperLegRight,
    lowerLegRight,
    partCount
};

float hingeFrictionTorque(Part child) {
    if (child == lowerArmLeft || child == lowerArmRight) return 2.f;
    if (child == lowerLegLeft || child == lowerLegRight) return .2f;
    return 0;
}

b3Pos toB3Pos(glm::vec3 value) {
    return {value.x, value.y, value.z};
}

b3Vec3 toB3Vec(glm::vec3 value) {
    return {value.x, value.y, value.z};
}

b3Quat toB3(glm::quat value) {
    value = glm::normalize(value);
    return {{value.x, value.y, value.z}, value.w};
}

glm::vec3 fromB3(b3Pos value) {
    return {static_cast<float>(value.x), static_cast<float>(value.y), static_cast<float>(value.z)};
}

glm::quat fromB3(b3Quat value) {
    return glm::normalize(glm::quat(value.s, value.v.x, value.v.y, value.v.z));
}

glm::vec3 safePerpendicular(glm::vec3 value) {
    value = glm::normalize(value);
    const glm::vec3 helper = std::abs(value.y) < 0.8f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
    return glm::normalize(glm::cross(value, helper));
}

// Box3D capsules use their local Y axis as the segment axis.
glm::quat frameFromY(glm::vec3 axis, glm::vec3 xHint) {
    axis = glm::normalize(axis);
    glm::vec3 x = xHint - axis * glm::dot(xHint, axis);
    if (glm::dot(x, x) < 1e-6f) x = safePerpendicular(axis);
    x = glm::normalize(x);
    glm::vec3 z = glm::normalize(glm::cross(x, axis));
    x = glm::normalize(glm::cross(axis, z));
    return glm::normalize(glm::quat_cast(glm::mat3(x, axis, z)));
}

// Box3D uses the local Z axis as a spherical twist or revolute hinge axis.
glm::quat frameFromZ(glm::vec3 axis, glm::vec3 xHint) {
    axis = glm::normalize(axis);
    glm::vec3 x = xHint - axis * glm::dot(xHint, axis);
    if (glm::dot(x, x) < 1e-6f) x = safePerpendicular(axis);
    x = glm::normalize(x);
    const glm::vec3 y = glm::normalize(glm::cross(axis, x));
    x = glm::normalize(glm::cross(y, axis));
    return glm::normalize(glm::quat_cast(glm::mat3(x, y, axis)));
}

constexpr std::array<float, partCount> masses{12, 25, 5, 2.2f, 1.6f, 2.2f, 1.6f, 7.5f, 4, 7.5f, 4};

class Ragdoll {
public:
    Ragdoll(PhysicsWorld& simulation, ZombieDetachedParts& detached, glm::vec3 feet, float yaw, glm::vec3 impulse, int collisionGroup,
            const RagdollPose& reference, const RagdollPose& current, bool mobilePlayer)
        : simulation_(simulation), detached_(detached), world_(simulation.id()), feet_(feet), yaw_(yaw) {
        const auto facing = glm::mat3(glm::rotate(glm::mat4(1.0f), yaw, glm::vec3(0, 1, 0)));
        const auto forward = facing * glm::vec3(0, 0, 1);
        const auto position = [](const RagdollPose& pose, Part part) {
            return glm::vec3(pose.bones[part][3]);
        };
        if (!mobilePlayer) {
            auto groundDef = b3DefaultBodyDef();
            groundDef.type = b3_staticBody;
            groundDef.position = toB3Pos({feet.x, feet.y - 0.05f, feet.z});
            ground_ = b3CreateBody(world_, &groundDef);
            auto groundShape = b3DefaultShapeDef();
            groundShape.filter.categoryBits = ragdollFloorCategory;
            groundShape.filter.groupIndex = -collisionGroup;
            groundShape.enableCustomFiltering = true;
            const auto groundBox = b3MakeBoxHull(3.0f, 0.05f, 3.0f);
            b3CreateHullShape(ground_, &groundShape, &groundBox.base);
        }
        const float hipWidth = glm::distance(position(reference, upperLegLeft), position(reference, upperLegRight));
        const float shoulderWidth = glm::distance(position(reference, upperArmLeft), position(reference, upperArmRight));
        const std::array<float, partCount> radiusRatios{0.4f, 0.25f, 0.5f, 0.18f, 0.16f,
                                                      0.18f, 0.16f, 0.19f, 0.16f, 0.19f, 0.16f};
        for (int index = 0; index < partCount; ++index) {
            const auto part = static_cast<Part>(index);
            auto begin = position(reference, part);
            auto end = reference.tips[part];
            if (part == pelvis) {
                begin = position(reference, upperLegLeft);
                end = position(reference, upperLegRight);
            }
            const auto axis = end - begin;
            const float length = glm::length(axis);
            const auto rotation = length > 1e-5f ? frameFromY(axis, forward) : frameFromY({0, 1, 0}, forward);
            const auto referenceBody = poseTransform((begin + end) * 0.5f, rotation);
            referenceRotations_[part] = toB3(rigidRotation(referenceBody));
            const auto inverseBone = glm::inverse(reference.bones[part]);
            boneToBody_[part] = affineProduct(inverseBone, referenceBody);
            // Uniform source scale cancels in this delta. Normalize the resulting
            // axes because interpolated animation matrices can contain small shear.
            const auto live = affineProduct(current.bones[part] * inverseBone, referenceBody);
            const auto liveRotation = rigidRotation(live);
            const auto center = glm::vec3(live[3]);
            float radius = std::max(0.005f, length * radiusRatios[part]);
            if (part == torso) radius = std::max(0.005f, shoulderWidth * 0.34f);
            if (part == pelvis) radius = std::max(0.005f, hipWidth * 0.4f);
            radius = std::min(radius, std::max(0.005f, length * 0.5f));
            float halfLength = part == head ? 0.0f : std::max(0.0f, length * 0.5f - radius);

            // Capsule endpoints are inset from the anatomical joints. A radius
            // added beyond the foot used to start the calf below ground and the
            // solver lifted the entire skeleton to resolve that penetration.
            // Also trim a collider if an unusually low animation pose needs it;
            // never move the visible pose upward just to fit a collision shape.
            if (!mobilePlayer) {
                const float clearance = std::max(0.001f, center.y - feet.y);
                radius = std::min(radius, clearance);
                const float verticalAxis = std::abs((liveRotation * glm::vec3(0, 1, 0)).y);
                if (verticalAxis > 1e-5f)
                    halfLength = std::min(halfLength, std::max(0.0f, (clearance - radius) / verticalAxis));
            }
            bodies_[part] = addBody(center, liveRotation, radius, halfLength, masses[part], collisionGroup);
            simulation_.waterForces().limb(bodies_[part], radius, halfLength,
                                           part == torso || part == pelvis ? 880.f : 1080.f);
            if (part == lowerArmLeft || part == lowerArmRight) {
                const auto hand = part == lowerArmRight;
                handPoints_[hand] = b3Body_GetLocalPoint(bodies_[part], toB3Pos(current.tips[part]));
                if (current.fingers[hand])
                    fingerPoints_[hand] = b3Body_GetLocalPoint(bodies_[part], toB3Pos(*current.fingers[hand]));
            }
        }

        // Joint rotation frames come from the reference anatomy. Positional
        // anchors use the live joint, since intermediate spine/clavicle bones
        // need not keep their reference offsets when the animation bends them.
        const auto ball = [&](Part parent, Part child, float cone, float twist) {
            auto axis = reference.tips[child] - position(reference, child);
            if (glm::dot(axis, axis) < 1e-8f) axis = glm::vec3(0, 1, 0);
            const bool hip = mobilePlayer && (child == upperLegLeft || child == upperLegRight);
            addBallJoint(parent, child, position(current, child), frameFromZ(axis, forward), cone, -twist, twist,
                         hip ? 58.f : 0.f);
        };
        const auto hinge = [&](Part parent, Part child, glm::vec3 bendDirection, float lower, float upper) {
            auto direction = glm::normalize(reference.tips[parent] - position(reference, parent));
            auto bend = bendDirection - direction * glm::dot(bendDirection, direction);
            if (glm::dot(bend, bend) < 1e-6f) bend = safePerpendicular(direction);
            const auto frame = frameFromZ(glm::normalize(glm::cross(direction, glm::normalize(bend))), direction);
            addHingeJoint(parent, child, position(current, child), frame, lower, upper);
        };
        ball(pelvis, torso, 40, 35);
        ball(torso, head, 55, 70);
        ball(torso, upperArmLeft, 120, 95);
        ball(torso, upperArmRight, 120, 95);
        hinge(upperArmLeft, lowerArmLeft, forward, -20, 160);
        hinge(upperArmRight, lowerArmRight, forward, -20, 160);
        // Box3D caps the cone half-angle at 90 degrees. Centre an 80 degree
        // cone forward to allow 138 degrees of flexion and 22 of extension.
        ball(pelvis, upperLegLeft, mobilePlayer ? 80.f : 70.f, 45);
        ball(pelvis, upperLegRight, mobilePlayer ? 80.f : 70.f, 45);
        hinge(upperLegLeft, lowerLegLeft, -forward, -15, 165);
        hinge(upperLegRight, lowerLegRight, -forward, -15, 165);

        for (int part = 0; part < partCount; ++part)
            restBodies_[static_cast<std::size_t>(part)] = bodyTransform(static_cast<Part>(part));
        refreshRestInverses();
        initialPelvis_ = glm::vec3(restBodies_[pelvis][3]);
        b3Body_SetLinearVelocity(bodies_[pelvis], toB3Vec(impulse * 0.7f));
    }

    ~Ragdoll() {
        for (const auto body : bodies_) {
            simulation_.corpseSettling().untrack(body);
            detached_.forget(body);
            simulation_.untrackBodyMotion(body);
            simulation_.impacts().untrack(body);
            if (b3Body_IsValid(body)) b3DestroyBody(body);
        }
        if (b3Body_IsValid(ground_)) b3DestroyBody(ground_);
    }

    // Register only after construction, when this owner's address is stable.
    void trackMotion() {
        for (const auto body : bodies_) {
            simulation_.trackBodyMotion(body, revision_);
            simulation_.corpseSettling().track(body);
        }
    }
    std::uint64_t revision() const { return revision_; }
    bool sleeping() const {
        for (const auto body : bodies_) if (b3Body_IsAwake(body)) return false;
        return true;
    }
    bool hasBodyBelow(float cutoffY) const {
        for (const auto body : bodies_)
            if (b3Body_ComputeAABB(body).upperBound.y < cutoffY) return true;
        return false;
    }
    void prepareScenePhysics(PhysicsScene& scene) {
        constexpr float predictionSeconds = .2f;
        const glm::vec3 padding(1);
        for (const auto body : bodies_) {
            if (sceneSupported_ && !b3Body_IsAwake(body)) continue;
            const auto bounds = b3Body_ComputeAABB(body);
            const auto velocity = b3Body_GetLinearVelocity(body);
            const auto travel = predictionSeconds * glm::vec3(velocity.x, velocity.y, velocity.z);
            const glm::vec3 minimum(bounds.lowerBound.x, bounds.lowerBound.y, bounds.lowerBound.z);
            const glm::vec3 maximum(bounds.upperBound.x, bounds.upperBound.y, bounds.upperBound.z);
            // A carried limb may be far from the torso. Preparing each part
            // avoids loading all the cells between disconnected components.
            scene.ensureNear(minimum + glm::min(travel, glm::vec3(0)) - padding,
                             maximum + glm::max(travel, glm::vec3(0)) + padding);
        }
        if (!sceneSupported_) {
            // Retain fallback support if preparing any part throws.
            if (b3Body_IsValid(ground_)) b3DestroyBody(ground_);
            ground_ = {};
            sceneSupported_ = true;
            invalidateSettling();
        }
    }
    void translate(glm::vec3 displacement) {
        invalidateSettling();
        for (const auto body : bodies_) {
            b3Body_SetTransform(body, toB3Pos(fromB3(b3Body_GetPosition(body)) + displacement), b3Body_GetRotation(body));
            b3Body_SetAwake(body, true);
        }
        if (b3Body_IsValid(ground_))
            b3Body_SetTransform(ground_, toB3Pos(fromB3(b3Body_GetPosition(ground_)) + displacement), b3Body_GetRotation(ground_));
        ++revision_;
    }
    void shiftReference(glm::vec3 displacement) {
        for (auto& rest : restBodies_) rest[3] += glm::vec4(displacement, 0);
        refreshRestInverses();
        initialPelvis_ += displacement;
        feet_ += displacement;
    }
    void applyImpulse(Part part, glm::vec3 impulse) {
        simulation_.corpseSettling().invalidate(bodies_[part]);
        b3Body_ApplyLinearImpulseToCenter(bodies_[part], toB3Vec(impulse), true);
        ++revision_;
    }

    void addLinearVelocity(Part part, glm::vec3 velocity) {
        const auto body = bodies_[part];
        if (b3Body_GetType(body) != b3_dynamicBody) return;
        simulation_.corpseSettling().invalidate(body);
        const auto current = b3Body_GetLinearVelocity(body);
        b3Body_SetLinearVelocity(body, {current.x + velocity.x, current.y + velocity.y, current.z + velocity.z});
        b3Body_SetAwake(body, true);
        ++revision_;
    }

    void addAngularVelocity(Part part, glm::vec3 velocity) {
        const auto body = bodies_[part];
        simulation_.corpseSettling().invalidate(body);
        const auto current = b3Body_GetAngularVelocity(body);
        b3Body_SetAngularVelocity(body, {current.x + velocity.x, current.y + velocity.y, current.z + velocity.z});
        b3Body_SetAwake(body, true);
        ++revision_;
    }

    void sever(Part child) {
        if (child <= pelvis || child >= partCount) throw std::invalid_argument("Invalid severed ragdoll joint");
        // Reset both resulting components before removing their connection.
        invalidateSettling();
        auto& joint = joints_[child];
        if (b3Joint_IsValid(joint)) {
            b3DestroyJoint(joint, true);
            joint = b3_nullJointId;
            // Light pieces can leave the local floor before sliding/rolling
            // friction stops them. Drag limits travel without changing launch
            // impulse or adding velocity to the whole detached assembly.
            b3Body_SetLinearDamping(bodies_[child], 1.5f);
            ++revision_;
        }
        for (const auto body : bodies_) b3Body_SetAwake(body, true);
        // Each detached root is one fetchable assembly. A severed upper arm or
        // thigh retains its connected distal segment; a later cut refreshes it.
        for (int root = upperArmLeft; root < partCount; ++root) {
            if (b3Joint_IsValid(joints_[root])) continue;
            std::array<b3BodyId,2> assembly{bodies_[root],{}};
            std::size_t count = 1;
            if ((root == upperArmLeft || root == upperArmRight || root == upperLegLeft || root == upperLegRight) &&
                b3Joint_IsValid(joints_[root+1])) assembly[count++] = bodies_[root+1];
            detached_.record(static_cast<RagdollPart>(root),assembly,count,revision_);
        }
    }


    void holdPose() {
        poseHeld_ = true;
        for (const auto body : bodies_) {
            simulation_.corpseSettling().setEnabled(body, false);
            simulation_.waterForces().enable(body, false);
        }
        for (const auto body : bodies_) {
            b3Body_SetAwake(body, true);
            // Player contacts use the bone-mesh surfaces, not these internal
            // mass/joint colliders. Retain their world and prop collisions.
            std::vector<b3ShapeId> shapes(b3Body_GetShapeCount(body));
            const int n = b3Body_GetShapes(body, shapes.data(), static_cast<int>(shapes.size()));
            for (int s = 0; s < n; ++s) {
                auto filter = b3Shape_GetFilter(shapes[s]);
                filter.maskBits &= ~playerBodyCategory;
                b3Shape_SetFilter(shapes[s], filter, false);
            }
        }
        ++revision_;
        // The rig has no separate feet/ankles. Fix each lower-leg frame at its
        // current pose, keeping the distal foot planted without solver drift.
        // Kinematic bodies remain movable through the owner's translate API.
        for (const auto part : {lowerLegLeft, lowerLegRight}) {
            b3Body_SetType(bodies_[part], b3_kinematicBody);
            b3Body_SetLinearVelocity(bodies_[part], b3Vec3_zero);
            b3Body_SetAngularVelocity(bodies_[part], b3Vec3_zero);
        }
        captureJoints();
    }

    void resistFall(float strength) {
        if (strength <= 0) {
            releasePose();
            return;
        }
        // Neither the feet nor the hips are anchored. Reducing the cap as
        // muscles give way must not recapture a new pose each frame.
        if (!poseHeld_) {
            poseHeld_ = true;
            captureJoints();
        }
        for (int child = torso; child < partCount; ++child) {
            const auto joint = joints_[child];
            if (!b3Joint_IsValid(joint)) continue;
            if (b3Joint_GetType(joint) == b3_sphericalJoint)
                b3SphericalJoint_SetMaxSpringTorque(joint, (child == torso ? 20.f : 6.f) * strength);
            else b3RevoluteJoint_SetMaxSpringTorque(joint, 5.f * strength);
        }
    }

    void captureJoints() {
        // Stiffness scales with frequency squared: sqrt(5) times the original
        // 3 Hz makes these pose springs five times stiffer at the same inertia.
        const float poseSpringHertz = 3.f * std::sqrt(5.f);
        // The spine, hips, and knees carry the whole upper-body load. Give those
        // joints 25 times the limb stiffness (five times the frequency) so
        // gravity cannot fold the planted rig while arms still yield to hits.
        const float supportSpringHertz = 5.f * poseSpringHertz;
        for (const auto j : joints_) {
            if (!b3Joint_IsValid(j) || b3Joint_GetType(j) != b3_sphericalJoint) continue;
            // A punch may recapture a rig that was using capped attack drives.
            b3SphericalJoint_SetMaxSpringTorque(j, std::numeric_limits<float>::max());
            // Loose corpses use static joint friction. In a held pose that
            // brake can stop recovery short of the spring's target rotation.
            b3SphericalJoint_EnableMotor(j, false);
            const auto a = b3Joint_GetBodyA(j), b = b3Joint_GetBodyB(j);
            const auto qa = b3MulQuat(b3Body_GetRotation(a), b3Joint_GetLocalFrameA(j).q);
            const auto qb = b3MulQuat(b3Body_GetRotation(b), b3Joint_GetLocalFrameB(j).q);
            b3SphericalJoint_SetTargetRotation(j, b3InvMulQuat(qa, qb));
            const bool supportsUpperBody = B3_ID_EQUALS(a, bodies_[pelvis]);
            const bool neck = B3_ID_EQUALS(b, bodies_[head]);
            const bool spine = B3_ID_EQUALS(b, bodies_[torso]);
            float springHertz = supportsUpperBody ? supportSpringHertz : poseSpringHertz;
            // Half frequency gives one quarter of the neck/spine stiffness.
            if (neck || spine) springHertz *= .5f;
            b3SphericalJoint_SetSpringHertz(j, springHertz);
            b3SphericalJoint_SetSpringDampingRatio(j, .8f);
            b3SphericalJoint_EnableSpring(j, true);
        }
        for (const auto j : joints_) {
            if (!b3Joint_IsValid(j) || b3Joint_GetType(j) != b3_revoluteJoint) continue;
            b3RevoluteJoint_SetMaxSpringTorque(j, std::numeric_limits<float>::max());
            b3RevoluteJoint_EnableMotor(j, false);
            b3RevoluteJoint_SetTargetAngle(j, b3RevoluteJoint_GetAngle(j));
            const auto parent = b3Joint_GetBodyA(j);
            const bool supportsUpperBody = B3_ID_EQUALS(parent, bodies_[upperLegLeft]) ||
                                          B3_ID_EQUALS(parent, bodies_[upperLegRight]);
            b3RevoluteJoint_SetSpringHertz(j, supportsUpperBody ? supportSpringHertz : poseSpringHertz);
            b3RevoluteJoint_SetSpringDampingRatio(j, .8f);
            b3RevoluteJoint_EnableSpring(j, true);
        }
    }

    void enableAttackContacts(bool windowSwing) {
        for (const auto body : bodies_) {
            std::vector<b3ShapeId> shapes(b3Body_GetShapeCount(body));
            const int count = b3Body_GetShapes(body, shapes.data(), static_cast<int>(shapes.size()));
            for (int i = 0; i < count; ++i) {
                auto filter = b3Shape_GetFilter(shapes[i]);
                filter.categoryBits = zombieAttackBodyCategory;
                filter.maskBits |= playerBodyCategory;
                b3Shape_SetFilter(shapes[i], filter, false);
                if (windowSwing && (B3_ID_EQUALS(body,bodies_[lowerArmLeft]) || B3_ID_EQUALS(body,bodies_[lowerArmRight])))
                    b3Shape_EnablePreSolveEvents(shapes[i], true);
            }
        }
        for (const auto part : {lowerArmLeft, lowerArmRight}) {
            auto shape = b3DefaultShapeDef();
            shape.density = 0;
            b3ShapeId existing{};
            b3Body_GetShapes(bodies_[part], &existing, 1);
            shape.filter = b3Shape_GetFilter(existing);
            const auto hand = part == lowerArmRight;
            const b3Sphere sphere{handPoints_[hand], .10f};
            shape.enablePreSolveEvents = windowSwing;
            handShapes_[hand] = b3CreateSphereShape(bodies_[part], &shape, &sphere);
            // Fingers retain their captured pose relative to the forearm.
            // Cover the panel and jamb so a fast swipe cannot hook behind
            // the free edge. This does not increase reach against players.
            if (fingerPoints_[hand]) {
                shape.filter.maskBits = doorBodyCategory | ordinaryBodyCategory;
                const b3Sphere fingers{*fingerPoints_[hand], .09f};
                handShapes_[2 + hand] = b3CreateSphereShape(bodies_[part], &shape, &fingers);
                b3Body_SetBullet(bodies_[part], true);
            }
            simulation_.impacts().trackZombieImpact(bodies_[part]);
        }
    }

    // The leg frames are kinematic during recovery. Lift the whole target
    // enough to clear the floor with both ends of each supported capsule.
    float recoveryLift(const RagdollPose& target, float floorY) const {
        float lift = 0;
        for (const auto part : {pelvis, upperLegLeft, lowerLegLeft, upperLegRight, lowerLegRight}) {
            const auto desired = target.bones[part] * boneToBody_[part];
            const auto rotation = rigidRotation(desired);
            const auto guard = [&](b3Vec3 local, float radius) {
                const auto p = glm::vec3(desired[3]) + rotation * glm::vec3(local.x, local.y, local.z);
                lift = std::max(lift, floorY + .005f + radius - p.y);
            };
            b3ShapeId shape{};
            b3Body_GetShapes(bodies_[part], &shape, 1);
            if (b3Shape_GetType(shape) == b3_capsuleShape) {
                const auto c = b3Shape_GetCapsule(shape);
                guard(c.center1, c.radius);
                guard(c.center2, c.radius);
            } else {
                const auto s = b3Shape_GetSphere(shape);
                guard(s.center, s.radius);
            }
        }
        return lift;
    }

    void drivePose(const RagdollPose& target, float seconds, std::optional<float> floorY = {}, bool windowSwing = false) {
        if (!driven_) {
            holdPose();
            // Muscle torque caps (N*m); preserve the existing absolute pose
            // targets, stiffness and damping. Other spring-held rigs are uncapped.
            b3SphericalJoint_SetMaxSpringTorque(joints_[torso], 120.f);
            b3SphericalJoint_SetMaxSpringTorque(joints_[head], 15.f);
            for (const auto part : {upperArmLeft, upperArmRight})
                b3SphericalJoint_SetMaxSpringTorque(joints_[part], 45.f);
            for (const auto part : {lowerArmLeft, lowerArmRight})
                b3RevoluteJoint_SetMaxSpringTorque(joints_[part], 25.f);
            // Locomotion owns the feet/root. Only the upper body participates
            // dynamically in an attack; there is no balance controller yet.
            for (const auto part : {pelvis, upperLegLeft, lowerLegLeft, upperLegRight, lowerLegRight})
                b3Body_SetType(bodies_[part], b3_kinematicBody);
            if (!floorY) enableAttackContacts(windowSwing);
            driven_ = true;
        }
        const glm::vec3 lift(0, floorY ? recoveryLift(target, *floorY) : 0, 0);
        std::array<glm::quat, partCount> rotations{};
        for (int part = 0; part < partCount; ++part) {
            const auto desired = target.bones[part] * boneToBody_[part];
            rotations[part] = rigidRotation(desired);
            if (b3Body_GetType(bodies_[part]) == b3_kinematicBody) {
                const b3WorldTransform transform{toB3Pos(glm::vec3(desired[3]) + lift), toB3(rotations[part])};
                b3Body_SetTargetTransform(bodies_[part], transform, seconds, true);
            }
        }
        targetJoints(rotations);
    }

    b3BodyId bodyId(std::size_t part) const { return bodies_[part]; }

    void driveFreePose(const RagdollPose& target, float curl) {
        if (!poseHeld_) {
            poseHeld_ = true;
            for (const auto body : bodies_) {
                simulation_.corpseSettling().setEnabled(body, false);
                b3Body_EnableHitEvents(body, true);
            }
            captureJoints();
        }
        // Only internal torques. Changing the pose cannot reset linear or
        // angular velocity, support the pelvis or anchor the player's feet.
        std::array<glm::quat, partCount> rotations{};
        for (int i = 0; i < partCount; ++i) {
            rotations[i] = rigidRotation(target.bones[i] * boneToBody_[i]);
            b3Body_SetAwake(bodies_[i], true);
        }
        targetJoints(rotations);
        for (int i = torso; i < partCount; ++i) {
            const auto j = joints_[i];
            const float strength = glm::mix(.28f, 1.f, curl);
            if (b3Joint_GetType(j) == b3_sphericalJoint) {
                const float limit = i == head ? 14.f : i == torso ? 85.f : i >= upperLegLeft ? 132.f : 50.f;
                b3SphericalJoint_SetMaxSpringTorque(j, strength * limit);
            } else {
                b3RevoluteJoint_SetMaxSpringTorque(j, strength * (i >= upperLegLeft ? 54.f : 22.f));
            }
        }
    }

    void targetJoints(const std::array<glm::quat, partCount>& rotations) {
        for (int child = torso; child < partCount; ++child) {
            const auto joint = joints_[child];
            if (!b3Joint_IsValid(joint)) continue;
            const auto parent = child == torso || child == upperLegLeft || child == upperLegRight ? pelvis :
                child == head || child == upperArmLeft || child == upperArmRight ? torso : child - 1;
            const auto qa = b3MulQuat(toB3(rotations[parent]), b3Joint_GetLocalFrameA(joint).q);
            const auto qb = b3MulQuat(toB3(rotations[child]), b3Joint_GetLocalFrameB(joint).q);
            const auto relative = b3InvMulQuat(qa, qb);
            if (b3Joint_GetType(joint) == b3_sphericalJoint) {
                b3SphericalJoint_SetTargetRotation(joint, relative);
                b3SphericalJoint_SetSpringHertz(joint, child == head ? 5.f : 10.f);
                b3SphericalJoint_SetSpringDampingRatio(joint, 1.f);
            } else {
                const float angle = 2.f * std::atan2(relative.v.z, relative.s);
                b3RevoluteJoint_SetTargetAngle(joint, std::remainder(angle, 2.f * pi));
                b3RevoluteJoint_SetSpringHertz(joint, 10.f);
                b3RevoluteJoint_SetSpringDampingRatio(joint, 1.f);
            }
        }
    }

    void releasePose() {
        if (!poseHeld_) return;
        for (const auto shape : handShapes_) if (b3Shape_IsValid(shape)) b3DestroyShape(shape, true);
        handShapes_ = {};
        for (const auto part : {lowerArmLeft, lowerArmRight}) b3Body_SetBullet(bodies_[part], false);
        for (const auto body : bodies_) {
            simulation_.impacts().untrack(body);
            b3Body_SetType(body, b3_dynamicBody);
            std::vector<b3ShapeId> shapes(b3Body_GetShapeCount(body));
            const int count = b3Body_GetShapes(body, shapes.data(), static_cast<int>(shapes.size()));
            for (int i = 0; i < count; ++i) {
                auto filter = b3Shape_GetFilter(shapes[i]);
                filter.categoryBits = ragdollBodyCategory;
                filter.maskBits |= playerBodyCategory;
                b3Shape_EnablePreSolveEvents(shapes[i], false);
                b3Shape_SetFilter(shapes[i], filter, false);
            }
        }
        for (int child = torso; child < partCount; ++child) {
            const auto joint = joints_[child];
            if (!b3Joint_IsValid(joint)) continue;
            if (b3Joint_GetType(joint) == b3_sphericalJoint) {
                b3SphericalJoint_EnableSpring(joint, false);
                b3SphericalJoint_EnableMotor(joint, child == head || child == upperArmLeft || child == upperArmRight);
            } else {
                b3RevoluteJoint_EnableSpring(joint, false);
                const float torque = hingeFrictionTorque(static_cast<Part>(child));
                b3RevoluteJoint_SetMotorSpeed(joint, 0);
                b3RevoluteJoint_SetMaxMotorTorque(joint, torque);
                b3RevoluteJoint_EnableMotor(joint, torque > 0);
            }
        }
        driven_ = false;
        poseHeld_ = false;
        for (const auto body : bodies_) {
            simulation_.corpseSettling().setEnabled(body, true);
            simulation_.waterForces().enable(body, true);
        }
        ++revision_;
    }

    bool ownsBody(b3BodyId body) const {
        return std::any_of(bodies_.begin(), bodies_.end(), [&](b3BodyId id) { return B3_ID_EQUALS(id, body); });
    }

    bool settled() const {
        // Limbs can twitch after the trunk has come to rest.
        for (const auto part : {pelvis, torso}) {
            const auto v = b3Body_GetLinearVelocity(bodies_[part]);
            const auto w = b3Body_GetAngularVelocity(bodies_[part]);
            if (b3Dot(v, v) > .12f * .12f || b3Dot(w, w) > .8f * .8f) return false;
        }
        return true;
    }

    glm::vec3 pelvisPosition() const { return fromB3(b3Body_GetPosition(bodies_[pelvis])); }

    glm::mat4 rootTransform() const {
        const auto position = pelvisPosition();
        // Preserve the exact instance frame at handoff; the skinning matrices
        // carry every body rotation. No assumed pelvis height or yaw is needed.
        return glm::rotate(glm::translate(glm::mat4(1), feet_ + position - initialPelvis_),
                           yaw_, glm::vec3(0, 1, 0));
    }

    glm::mat4 bodyTransform(Part part) const {
        const auto transform = b3Body_GetTransform(bodies_[part]);
        return poseTransform(fromB3(transform.p), fromB3(transform.q));
    }

    const std::array<glm::mat4, partCount>& restBodyTransforms() const { return restBodies_; }

    std::array<glm::vec3, partCount> bodyPositions() const {
        std::array<glm::vec3, partCount> positions;
        for (std::size_t i = 0; i < bodies_.size(); ++i)
            positions[i] = fromB3(b3Body_GetPosition(bodies_[i]));
        return positions;
    }

    std::array<glm::mat4, partCount> bodyTransforms() const {
        std::array<glm::mat4, partCount> result{};
        for (int part = 0; part < partCount; ++part) result[static_cast<std::size_t>(part)] = bodyTransform(static_cast<Part>(part));
        return result;
    }

    std::array<ZombieRagdollWorld::Capsule, partCount> corpseCapsules() const {
        std::array<ZombieRagdollWorld::Capsule, partCount> result{};
        for (std::size_t i = 0; i < bodies_.size(); ++i) {
            const auto body = bodies_[i];
            b3ShapeId shape{};
            // Releasing a living rig removes its extra attacking hand shapes.
            if (b3Body_GetShapes(body, &shape, 1) != 1) continue;
            const auto point = [body](b3Vec3 p) { return fromB3(b3Body_GetWorldPoint(body, p)); };
            if (b3Shape_GetType(shape) == b3_capsuleShape) {
                const auto c = b3Shape_GetCapsule(shape);
                result[i] = {point(c.center1), point(c.center2), c.radius};
            } else if (b3Shape_GetType(shape) == b3_sphereShape) {
                const auto s = b3Shape_GetSphere(shape);
                result[i] = {point(s.center), point(s.center), s.radius};
            }
        }
        return result;
    }

    const std::array<glm::mat4, partCount>& inverseRestBodyTransforms() const { return inverseRestBodies_; }

private:
    void refreshRestInverses() {
        for (std::size_t part = 0; part < restBodies_.size(); ++part)
            inverseRestBodies_[part] = glm::inverse(restBodies_[part]);
    }

    void invalidateSettling() {
        for (const auto body : bodies_) simulation_.corpseSettling().invalidate(body);
    }

    static glm::quat rigidRotation(const glm::mat4& matrix) {
        auto x = glm::normalize(glm::vec3(matrix[0]));
        auto y = glm::vec3(matrix[1]) - x * glm::dot(x, glm::vec3(matrix[1]));
        if (glm::dot(y, y) < 1e-8f) y = safePerpendicular(x);
        y = glm::normalize(y);
        return glm::normalize(glm::quat_cast(glm::mat3(x, y, glm::cross(x, y))));
    }

    b3Transform localJointFrame(Part part, glm::vec3 pivot, glm::quat referenceRotation) const {
        b3Transform result = b3Transform_identity;
        result.p = b3Body_GetLocalPoint(bodies_[part], toB3Pos(pivot));
        result.q = b3InvMulQuat(referenceRotations_[part], toB3(referenceRotation));
        return result;
    }

    b3BodyId addBody(glm::vec3 center, glm::quat rotation, float radius, float halfLength,
                     float mass, int collisionGroup) {
        auto bodyDef = b3DefaultBodyDef();
        bodyDef.type = b3_dynamicBody;
        bodyDef.position = toB3Pos(center);
        bodyDef.rotation = toB3(rotation);
        bodyDef.linearDamping = 0.025f;
        bodyDef.angularDamping = 0.045f;
        const auto body = b3CreateBody(world_, &bodyDef);
        auto shapeDef = b3DefaultShapeDef();
        shapeDef.filter.categoryBits = ragdollBodyCategory;
        shapeDef.density = mass / (pi * radius * radius * (2 * halfLength) + (4.0f / 3.0f) * pi * radius * radius * radius);
        shapeDef.baseMaterial.friction = 0.6f;
        // Sliding friction alone cannot stop spheres/capsules rolling. Apply
        // contact resistance so detached pieces settle without damping air spin.
        shapeDef.baseMaterial.rollingResistance = 0.2f;
        shapeDef.filter.groupIndex = collisionGroup;
        if (halfLength > 1e-5f) {
            const b3Capsule capsule{{0, -halfLength, 0}, {0, halfLength, 0}, radius};
            b3CreateCapsuleShape(body, &shapeDef, &capsule);
        } else {
            const b3Sphere sphere{{0, 0, 0}, radius};
            b3CreateSphereShape(body, &shapeDef, &sphere);
        }
        return body;
    }

    void addBallJoint(Part parent, Part child, glm::vec3 pivot, glm::quat referenceFrame,
                      float cone, float lowerTwist, float upperTwist, float forwardDegrees) {
        auto joint = b3DefaultSphericalJointDef();
        joint.base.bodyIdA = bodies_[parent];
        joint.base.bodyIdB = bodies_[child];
        const auto centre = referenceFrame * glm::angleAxis(glm::radians(forwardDegrees),glm::vec3(0,1,0));
        joint.base.localFrameA = localJointFrame(parent, pivot, centre);
        joint.base.localFrameB = localJointFrame(child, pivot, referenceFrame);
        joint.base.collideConnected = false;
        joint.enableConeLimit = true;
        joint.coneAngle = cone * B3_DEG_TO_RAD;
        joint.enableTwistLimit = true;
        joint.lowerTwistAngle = lowerTwist * B3_DEG_TO_RAD;
        joint.upperTwistAngle = upperTwist * B3_DEG_TO_RAD;
        if (child == head || child == upperArmLeft || child == upperArmRight) {
            // Joint friction at the neck and shoulders opposes relative motion
            // without pulling toward an authored pose. Severing removes this
            // resistance together with the connection.
            joint.enableMotor = true;
            joint.motorVelocity = {0, 0, 0};
            joint.maxMotorTorque = 4.0f; // N*m, shared across the three rotation axes.
        }
        joints_[child] = b3CreateSphericalJoint(world_, &joint);
    }

    void addHingeJoint(Part parent, Part child, glm::vec3 pivot, glm::quat referenceFrame,
                       float lower, float upper) {
        auto joint = b3DefaultRevoluteJointDef();
        joint.base.bodyIdA = bodies_[parent];
        joint.base.bodyIdB = bodies_[child];
        joint.base.localFrameA = localJointFrame(parent, pivot, referenceFrame);
        joint.base.localFrameB = localJointFrame(child, pivot, referenceFrame);
        joint.base.collideConnected = false;
        joint.enableLimit = true;
        joint.lowerAngle = lower * B3_DEG_TO_RAD;
        joint.upperAngle = upper * B3_DEG_TO_RAD;
        const float torque = hingeFrictionTorque(child);
        if (torque > 0) {
            // Passive hinge friction opposes swing without an authored pose.
            // Knees need a lighter brake than elbows to preserve the collapse.
            joint.enableMotor = true;
            joint.motorSpeed = 0;
            joint.maxMotorTorque = torque; // N*m around the hinge axis.
        }
        joints_[child] = b3CreateRevoluteJoint(world_, &joint);
    }

    PhysicsWorld& simulation_;
    ZombieDetachedParts& detached_;
    std::uint64_t revision_ = 1;
    b3WorldId world_ = b3_nullWorldId;
    b3BodyId ground_{};
    std::array<b3BodyId, partCount> bodies_{};
    std::array<b3JointId, partCount> joints_{};
    std::array<glm::mat4, partCount> restBodies_{};
    std::array<glm::mat4, partCount> inverseRestBodies_{};
    std::array<b3Quat, partCount> referenceRotations_{};
    std::array<glm::mat4, partCount> boneToBody_{};
    std::array<b3Vec3, 2> handPoints_{};
    std::array<std::optional<b3Vec3>, 2> fingerPoints_{};
    std::array<b3ShapeId, 4> handShapes_{};
    bool poseHeld_ = false;
    bool driven_ = false;
    bool sceneSupported_ = false;
    glm::vec3 feet_{0};
    glm::vec3 initialPelvis_{0};
    float yaw_ = 0;
};

} // namespace

struct ZombieRagdollWorld::Impl {
    explicit Impl(std::shared_ptr<PhysicsWorld> world) : simulation(std::move(world)), detached(simulation) {}
    struct Entry {
        std::unique_ptr<Ragdoll> ragdoll;
    };

    // Declared first so entries destroy their bodies before releasing the world.
    std::shared_ptr<PhysicsWorld> simulation;
    ZombieDetachedParts detached;
    std::vector<Entry> entries;
};

ZombieRagdollWorld::ZombieRagdollWorld() : ZombieRagdollWorld(std::make_shared<PhysicsWorld>()) {}
ZombieRagdollWorld::ZombieRagdollWorld(std::shared_ptr<PhysicsWorld> world) {
    if (!world) throw std::invalid_argument("Ragdolls require a physics world");
    impl_ = std::make_unique<Impl>(std::move(world));
}
ZombieRagdollWorld::~ZombieRagdollWorld() = default;
ZombieRagdollWorld::ZombieRagdollWorld(ZombieRagdollWorld&&) noexcept = default;
ZombieRagdollWorld& ZombieRagdollWorld::operator=(ZombieRagdollWorld&&) noexcept = default;

float ZombieRagdollWorld::massKg() {
    float mass = 0;
    for (const float part : masses) mass += part;
    return mass;
}

std::size_t ZombieRagdollWorld::create(glm::vec3 feet, float yaw, glm::vec3 impulse) {
    RagdollPose pose;
    const auto root = glm::rotate(glm::translate(glm::mat4(1), feet), yaw, glm::vec3(0, 1, 0));
    const std::array<glm::vec3, partCount> joints{{
        {0, 0.95f, 0}, {0, 1.05f, 0}, {0, 1.62f, 0},
        {0.2f, 1.5f, 0}, {0.48f, 1.5f, 0}, {-0.2f, 1.5f, 0}, {-0.48f, 1.5f, 0},
        {0.1f, 0.95f, 0}, {0.12f, 0.55f, 0}, {-0.1f, 0.95f, 0}, {-0.12f, 0.55f, 0}
    }};
    const std::array<glm::vec3, partCount> tips{{
        {0, 1.05f, 0}, {0, 1.58f, 0}, {0, 1.8f, 0},
        {0.48f, 1.5f, 0}, {0.75f, 1.5f, 0}, {-0.48f, 1.5f, 0}, {-0.75f, 1.5f, 0},
        {0.12f, 0.55f, 0}, {0.14f, 0.1f, 0}, {-0.12f, 0.55f, 0}, {-0.14f, 0.1f, 0}
    }};
    for (int part = 0; part < partCount; ++part) {
        pose.bones[part] = glm::translate(root, joints[part]);
        pose.tips[part] = glm::vec3(root * glm::vec4(tips[part], 1));
    }
    return create(feet, yaw, impulse, pose, pose);
}

std::size_t ZombieRagdollWorld::create(glm::vec3 feet, float yaw, glm::vec3 impulse,
                                      const RagdollPose& referencePose, const RagdollPose& currentPose, bool mobilePlayer) {
    const auto finite = [](glm::vec3 value) {
        return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
    };
    if (!impl_ || !finite(feet) || !std::isfinite(yaw) || !finite(impulse))
        throw std::invalid_argument("Ragdoll creation requires finite transforms and impulse");
    for (const auto* pose : {&referencePose, &currentPose}) {
        for (std::size_t part = 0; part < ragdollPartCount; ++part) {
            if (!finite(pose->tips[part])) throw std::invalid_argument("Ragdoll endpoints must be finite");
            for (int column = 0; column < 4; ++column)
                for (int row = 0; row < 4; ++row)
                    if (!std::isfinite(pose->bones[part][column][row]))
                        throw std::invalid_argument("Ragdoll bones must be finite");
            const float determinant = glm::determinant(pose->bones[part]);
            if (!std::isfinite(determinant) || determinant == 0)
                throw std::invalid_argument("Ragdoll bones must have invertible transforms");
        }
    }
    // Validate dimensions before creating any Box3D resources. In particular,
    // hinge construction needs a nonzero anatomical segment direction.
    for (std::size_t part = torso; part < ragdollPartCount; ++part) {
        const float length = glm::distance(glm::vec3(referencePose.bones[part][3]), referencePose.tips[part]);
        if (!std::isfinite(length) || length < 1e-5f)
            throw std::invalid_argument("Ragdoll reference segments must have positive length");
    }
    const float hipWidth = glm::distance(glm::vec3(referencePose.bones[upperLegLeft][3]),
                                        glm::vec3(referencePose.bones[upperLegRight][3]));
    if (!std::isfinite(hipWidth) || hipWidth < 1e-5f)
        throw std::invalid_argument("Ragdoll reference hips must be separated");
    const auto group = impl_->simulation->allocateCollisionGroup();
    auto ragdoll = std::make_unique<Ragdoll>(*impl_->simulation, impl_->detached, feet, yaw, impulse, group, referencePose, currentPose, mobilePlayer);
    ragdoll->trackMotion();
    impl_->entries.push_back({std::move(ragdoll)});
    return impl_->entries.size() - 1;
}

void ZombieRagdollWorld::step(float seconds) {
    if (impl_) impl_->simulation->step(seconds);
}

void ZombieRagdollWorld::prepareScenePhysics(std::size_t handle, PhysicsScene& scene) {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    impl_->entries[handle].ragdoll->prepareScenePhysics(scene);
}

bool ZombieRagdollWorld::valid(std::size_t handle) const {
    return impl_ && handle < impl_->entries.size() && impl_->entries[handle].ragdoll;
}
std::uint64_t ZombieRagdollWorld::poseRevision(std::size_t handle) const {
    return valid(handle) ? impl_->entries[handle].ragdoll->revision() : 0;
}
bool ZombieRagdollWorld::sleeping(std::size_t handle) const {
    return valid(handle) && impl_->entries[handle].ragdoll->sleeping();
}
bool ZombieRagdollWorld::hasBodyBelow(std::size_t handle, float cutoffY) const {
    return valid(handle) && impl_->entries[handle].ragdoll->hasBodyBelow(cutoffY);
}
void ZombieRagdollWorld::translate(std::size_t handle, glm::vec3 displacement) {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    if (!std::isfinite(displacement.x) || !std::isfinite(displacement.y) || !std::isfinite(displacement.z))
        throw std::invalid_argument("Ragdoll translation must be finite");
    impl_->entries[handle].ragdoll->translate(displacement);
}
void ZombieRagdollWorld::translateWithRoot(std::size_t handle, glm::vec3 displacement) {
    translate(handle, displacement);
    impl_->entries[handle].ragdoll->shiftReference(displacement);
}
void ZombieRagdollWorld::applyBodyImpact(std::size_t handle, glm::vec3 impulse, glm::vec3 point) {
    if (impulse == glm::vec3(0)) return;
    const auto parts = bodyPositions(handle);
    std::size_t nearest = 0;
    for (std::size_t i = 1; i < parts.size(); ++i)
        if (glm::distance(parts[i], point) < glm::distance(parts[nearest], point)) nearest = i;
    // Keep at most 6 m/s of relative recoil on the contacted segment.
    // Carry the rest as common velocity, conserving total linear impulse.
    const float fraction = std::min(1.f, 6.f * masses[nearest] / glm::length(impulse));
    if (fraction < 1.f) {
        const auto velocity = impulse * ((1.f - fraction) / massKg());
        for (std::size_t i = 0; i < parts.size(); ++i)
            addLinearVelocity(handle, static_cast<RagdollPart>(i), velocity);
    }
    applyImpulse(handle, static_cast<RagdollPart>(nearest), impulse * fraction);
}
void ZombieRagdollWorld::applyImpulse(std::size_t handle, RagdollPart part, glm::vec3 impulse) {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    if (static_cast<std::size_t>(part) >= ragdollPartCount || !std::isfinite(impulse.x) ||
        !std::isfinite(impulse.y) || !std::isfinite(impulse.z))
        throw std::invalid_argument("Ragdoll impulse requires a valid part and finite vector");
    impl_->entries[handle].ragdoll->applyImpulse(static_cast<Part>(part), impulse);
}
void ZombieRagdollWorld::sever(std::size_t handle, RagdollPart child) {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    if (child == RagdollPart::pelvis || std::size_t(child) >= ragdollPartCount)
        throw std::invalid_argument("Invalid severed ragdoll joint");
    impl_->entries[handle].ragdoll->sever(static_cast<Part>(child));
}
ZombieDetachedParts& ZombieRagdollWorld::detachedParts() { return impl_->detached; }
void ZombieRagdollWorld::addAngularVelocity(std::size_t handle, RagdollPart part, glm::vec3 velocity) {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    if (std::size_t(part) >= ragdollPartCount || !std::isfinite(velocity.x) ||
        !std::isfinite(velocity.y) || !std::isfinite(velocity.z))
        throw std::invalid_argument("Angular velocity requires a valid part and finite vector");
    impl_->entries[handle].ragdoll->addAngularVelocity(static_cast<Part>(part), velocity);
}
void ZombieRagdollWorld::addLinearVelocity(std::size_t handle, RagdollPart part, glm::vec3 velocity) {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    if (std::size_t(part) >= ragdollPartCount || !std::isfinite(velocity.x) ||
        !std::isfinite(velocity.y) || !std::isfinite(velocity.z))
        throw std::invalid_argument("Linear velocity requires a valid part and finite vector");
    impl_->entries[handle].ragdoll->addLinearVelocity(static_cast<Part>(part), velocity);
}
void ZombieRagdollWorld::destroy(std::size_t handle) {
    if (valid(handle)) impl_->entries[handle].ragdoll.reset();
}
void ZombieRagdollWorld::holdPose(std::size_t handle) {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    impl_->entries[handle].ragdoll->holdPose();
}
void ZombieRagdollWorld::resistFall(std::size_t handle, float strength) {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    impl_->entries[handle].ragdoll->resistFall(std::clamp(strength, 0.f, 1.f));
}
void ZombieRagdollWorld::driveFreePose(std::size_t handle, const RagdollPose& target, float curl) {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    impl_->entries[handle].ragdoll->driveFreePose(target, std::clamp(curl, 0.f, 1.f));
}
b3BodyId ZombieRagdollWorld::bodyId(std::size_t handle, RagdollPart part) const {
    if (!valid(handle) || part >= RagdollPart::count) throw std::out_of_range("Invalid ragdoll body");
    return impl_->entries[handle].ragdoll->bodyId(static_cast<std::size_t>(part));
}
bool ZombieRagdollWorld::settled(std::size_t handle) const {
    return valid(handle) && impl_->entries[handle].ragdoll->settled();
}
glm::vec3 ZombieRagdollWorld::pelvisPosition(std::size_t handle) const {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    return impl_->entries[handle].ragdoll->pelvisPosition();
}
void ZombieRagdollWorld::driveRecovery(std::size_t handle, const RagdollPose& target, float seconds, float floorY) {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    if (!std::isfinite(seconds) || seconds <= 0 || !std::isfinite(floorY))
        throw std::invalid_argument("Invalid recovery target");
    impl_->entries[handle].ragdoll->drivePose(target, seconds, floorY);
}
void ZombieRagdollWorld::drivePose(std::size_t handle, const RagdollPose& target, float seconds, bool windowSwing) {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    if (!std::isfinite(seconds) || seconds <= 0) throw std::invalid_argument("Invalid pose drive interval");
    impl_->entries[handle].ragdoll->drivePose(target, seconds, {}, windowSwing);
}
void ZombieRagdollWorld::releasePose(std::size_t handle) {
    if (!valid(handle)) throw std::out_of_range("Invalid ragdoll handle");
    impl_->entries[handle].ragdoll->releasePose();
}
bool ZombieRagdollWorld::ownsBody(std::size_t handle, b3BodyId body) const {
    return valid(handle) && impl_->entries[handle].ragdoll->ownsBody(body);
}


glm::mat4 ZombieRagdollWorld::rootTransform(std::size_t handle) const {
    if (!valid(handle)) return glm::mat4(1.0f);
    return impl_->entries[handle].ragdoll->rootTransform();
}

std::array<glm::vec3, ragdollPartCount> ZombieRagdollWorld::bodyPositions(std::size_t handle) const {
    if (!valid(handle)) return {};
    return impl_->entries[handle].ragdoll->bodyPositions();
}

std::array<glm::mat4, ragdollPartCount> ZombieRagdollWorld::bodyTransforms(std::size_t handle) const {
    if (!valid(handle)) return {};
    return impl_->entries[handle].ragdoll->bodyTransforms();
}

std::array<ZombieRagdollWorld::Capsule, ragdollPartCount> ZombieRagdollWorld::corpseCapsules(std::size_t handle) const {
    if (!valid(handle)) return {};
    return impl_->entries[handle].ragdoll->corpseCapsules();
}

std::array<glm::mat4, ragdollPartCount> ZombieRagdollWorld::restBodyTransforms(std::size_t handle) const {
    if (!valid(handle)) return {};
    return impl_->entries[handle].ragdoll->restBodyTransforms();
}

std::array<glm::mat4, ragdollPartCount> ZombieRagdollWorld::inverseRestBodyTransforms(std::size_t handle) const {
    if (!valid(handle)) return {};
    return impl_->entries[handle].ragdoll->inverseRestBodyTransforms();
}

std::size_t ZombieRagdollWorld::count() const {
    if (!impl_) return 0;
    return static_cast<std::size_t>(std::count_if(impl_->entries.begin(), impl_->entries.end(),
        [](const auto& entry) { return bool(entry.ragdoll); }));
}

} // namespace viewer
