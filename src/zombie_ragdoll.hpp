#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <array>
#include <cstdint>
#include <box3d/id.h>

#include <glm/glm.hpp>

#include "zombie_skeleton.hpp"

namespace viewer {

class PhysicsWorld;
class PhysicsScene;
class ZombieDetachedParts;

// World-space skeleton transforms and distal joint positions, in meters.
// Bone matrices may include asset scale; physics uses their rigid motion only.
// Torso's tip is the neck, head's tip is above the skull, and limb tips are
// elbows/hands/knees/feet. The pelvis tip is unused (hips define its width).
struct RagdollPose {
    std::array<glm::mat4, ragdollPartCount> bones{};
    std::array<glm::vec3, ragdollPartCount> tips{};
    // Distal knuckles on the captured attack pose, left then right.
    std::array<std::optional<glm::vec3>, 2> fingers{};
};

// Box3D-backed corpse and living attack rigs. New rigs have a small flat
// fallback floor until prepared against the shared scene collision.
class ZombieRagdollWorld {
public:
    ZombieRagdollWorld();
    explicit ZombieRagdollWorld(std::shared_ptr<PhysicsWorld> world);
    ~ZombieRagdollWorld();
    ZombieRagdollWorld(ZombieRagdollWorld&&) noexcept;
    ZombieRagdollWorld& operator=(ZombieRagdollWorld&&) noexcept;
    ZombieRagdollWorld(const ZombieRagdollWorld&) = delete;
    ZombieRagdollWorld& operator=(const ZombieRagdollWorld&) = delete;

    static float massKg();
    std::size_t create(glm::vec3 feet, float yaw, glm::vec3 impulse);
    std::size_t create(glm::vec3 feet, float yaw, glm::vec3 impulse,
                       const RagdollPose& referencePose, const RagdollPose& currentPose, bool mobilePlayer = false);
    void step(float seconds);
    // Call before each fixed solve. The scene must use this rig's PhysicsWorld.
    // The first successful preparation replaces the rig's fallback floor;
    // subsequent calls prepare only awake parts, including detached limbs.
    void prepareScenePhysics(std::size_t handle, PhysicsScene& scene);
    bool valid(std::size_t handle) const;
    std::uint64_t poseRevision(std::size_t handle) const;
    bool sleeping(std::size_t handle) const;
    // True if any body's entire collider is below cutoffY (world Y-up meters),
    // including severed parts. The local fallback floor is excluded.
    bool hasBodyBelow(std::size_t handle, float cutoffY) const;
    // External mutations go through this owner so cached skinning cannot become
    // stale. Translation preserves the handoff reference; removal keeps IDs stable.
    void translate(std::size_t handle, glm::vec3 displacement);
    // A living push moves the actor's rest transform too. Carry its skinning
    // reference with the bodies so the translation applies only once.
    void translateWithRoot(std::size_t handle, glm::vec3 displacement);
    void applyImpulse(std::size_t handle, RagdollPart part, glm::vec3 impulse);
    // Transfer a new impact without launching a light extremity in isolation.
    void applyBodyImpact(std::size_t handle, glm::vec3 impulse, glm::vec3 point);
    // Add world-space linear velocity (meters/second) to this body only.
    void addLinearVelocity(std::size_t handle, RagdollPart part, glm::vec3 velocity);
    // Add world-space angular velocity (radians/second) to this body only.
    void addAngularVelocity(std::size_t handle, RagdollPart part, glm::vec3 velocity);
    void sever(std::size_t handle, RagdollPart child);
    ZombieDetachedParts& detachedParts();
    // Capture every joint's current relative rotation as a damped spring target.
    // Anchor both feet at their current poses; the upper body remains dynamic.
    // This rig has no separate feet, so anchors lock the lower-leg frames.
    void holdPose(std::size_t handle);
    // Capped joint resistance [0,1] without anchoring any body to the world.
    void resistFall(std::size_t handle, float strength);
    bool settled(std::size_t handle) const;
    glm::vec3 pelvisPosition(std::size_t handle) const;
    void driveRecovery(std::size_t handle, const RagdollPose& target, float seconds, float floorY);
    // Moving animation targets in world meters. Lower-body frames are supported;
    // torso/head/arms remain dynamic and follow damped joint springs.
    void drivePose(std::size_t handle, const RagdollPose& target, float seconds, bool windowSwing = false);
    // Drive only relative angles. All bodies remain dynamic, including the legs.
    void driveFreePose(std::size_t handle, const RagdollPose& target, float curl);
    b3BodyId bodyId(std::size_t handle, RagdollPart part) const;
    void releasePose(std::size_t handle); // Preserve current transforms/velocities for death.
    bool ownsBody(std::size_t handle, b3BodyId body) const;
    void destroy(std::size_t handle);
    [[nodiscard]] glm::mat4 rootTransform(std::size_t handle) const;
    [[nodiscard]] std::array<glm::vec3, ragdollPartCount> bodyPositions(std::size_t handle) const;
    [[nodiscard]] std::array<glm::mat4, ragdollPartCount> bodyTransforms(std::size_t handle) const;
    // World-space colliders of a loose rig, indexed by RagdollPart.
    struct Capsule { glm::vec3 a, b; float radius; };
    [[nodiscard]] std::array<Capsule, ragdollPartCount> corpseCapsules(std::size_t handle) const;
    // Body transforms at activation, for applying subsequent physics deltas
    // to the exact animation pose captured by the caller.
    [[nodiscard]] std::array<glm::mat4, ragdollPartCount> restBodyTransforms(std::size_t handle) const;
    // Recomputed only on activation and when a push carries the reference with the root.
    [[nodiscard]] std::array<glm::mat4, ragdollPartCount> inverseRestBodyTransforms(std::size_t handle) const;
    [[nodiscard]] std::size_t count() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace viewer
