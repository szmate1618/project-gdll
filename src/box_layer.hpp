#pragma once

#include "model.hpp"
#include "physics_world.hpp"
#include "physics_prop.hpp"
#include "prop_collider.hpp"
#include <box3d/types.h>
#include <glm/gtc/quaternion.hpp>
#include <memory>
#include <optional>
#include <string>

namespace viewer {
class PhysicsWorld;
struct Contact;
struct ContactVisitor;
struct CollisionBox;
struct GroundHit;
struct BoxPose {
    std::size_t index;
    glm::vec3 center, halfExtents;
    glm::quat rotation;
    glm::mat4 transform() const;
};
// Capsule contacts against an oriented rigid box, in world meters.
std::vector<Contact> boxContacts(const BoxPose& box, glm::vec3 feet, float radius, float height, float skin);

struct BoxRayHit {
    std::size_t box;
    glm::vec3 point, localPoint; // World and body-local meters.
    float distance;
    glm::vec3 normal{0};
    std::uint64_t materialId = 0;
};
using BoxPointState = PropPointState;
struct BoxSpawnMotion {
    glm::quat rotation{1,0,0,0};
    glm::vec3 velocity{0}, angularVelocity{0}; // World m/s and rad/s.
    float mass = 0; // kg; zero retains the crate mass estimate.
    bool continuous = false;
    float friction = .55f; // Coulomb coefficient at surface contacts.
    float linearDamping = .1f, angularDamping = .3f; // Per second.
    b3Filter filter{interiorBoxCategory,~ragdollFloorCategory,0};
    std::string acoustics = "crate";
    float acousticScale = 1; // Uniform instance scale, independent of mass.
    std::uint64_t materialId = 0; // Explicit surface classification; unknown by default.
    float displacement = 0; // Cubic metres. Zero uses the solid collider volume.
};

// Owns box-shaped dynamic props in the shared Y-up, meter-based simulation.
// Collision queries are read-only; pushing is an explicit dt-scaled action.
class BoxLayer {
public:
    explicit BoxLayer(std::shared_ptr<PhysicsWorld> world);
    ~BoxLayer();
    BoxLayer(const BoxLayer&) = delete;
    BoxLayer& operator=(const BoxLayer&) = delete;
    std::size_t add(glm::vec3 center, glm::vec3 size, const BoxSpawnMotion& motion = {});
    std::size_t addCompound(glm::vec3 center, const std::vector<PropCollider>& parts,
        const BoxSpawnMotion& motion = {});
    // Call once after appending procedural contents, before their first step.
    void markInitialSettling(std::size_t first);
    // Replaces shapes on the same body, preserving its identity. An omitted
    // mass keeps the existing total; an authored mass also updates its inertia.
    void replaceColliders(std::size_t index, const std::vector<PropCollider>& parts,
        std::optional<float> massKg = {});
    // Dense removal moves the last box into this slot. Owners must update their
    // matching records and release any grips referencing these two indices.
    void remove(std::size_t index);
    // Destroy physics while preserving the slot/last pose for stable network IDs.
    // Retired slots never become active again on the authority. count() also
    // includes dormant interior slots which can regain their original IDs.
    void retire(std::size_t index);
    // Reserve a dense slot without ever allocating a body. An empty building
    // denotes a permanently removed box (or an absent network replica).
    void addInactive(BoxPose pose, std::string building = {});
    const std::string& dormantBuilding(std::size_t index) const;
    // Tests sleep or a sustained, supported rest pose while eviction is pending.
    bool settledForUnload(std::size_t index) const;
    bool canUnload(std::size_t index) const;
    void unload(std::size_t index, const std::string& building);
    void reactivate(std::size_t index);
    bool active(std::size_t index) const;
    bool belowHeight(std::size_t index, float cutoffY) const; // Complete world AABB below Y.
    void retireBelow(float cutoffY);
    std::size_t count() const;
    std::uint64_t revision() const;
    void wake();
    std::shared_ptr<PhysicsWorld> physicsWorld() const;
    std::optional<std::size_t> indexOf(const PhysicsProp& prop) const;
    PhysicsProp prop(std::size_t index) const;
    const std::vector<PropCollider>& colliders(std::size_t index) const;
    // Stable correspondence between authored collider parts and physical shapes.
    // Attached sensor shapes are deliberately outside this mapping.
    b3ShapeId colliderShape(std::size_t index, std::size_t part) const;
    std::optional<std::size_t> colliderIndex(std::size_t index, b3ShapeId shape) const;
    BoxPose pose(std::size_t index) const;
    // Apply a server pose without advancing local physics. Size is immutable.
    void setPose(std::size_t index, glm::vec3 center, glm::quat rotation);
    glm::vec3 velocity(std::size_t index) const; // World meters per second.
    float mass(std::size_t index) const; // Kilograms.
    BoxPointState pointState(std::size_t index, glm::vec3 localPoint) const;
    void applyImpulse(std::size_t index, glm::vec3 impulse, glm::vec3 point); // N*s, world meters.
    // Brake supported bodies; held/airborne bodies retain their spawn damping.
    void dampOnGroundContact(float linearDamping, float angularDamping);
    std::optional<BoxRayHit> raycast(glm::vec3 origin, glm::vec3 direction, float reach) const;
    std::vector<BoxPose> query(glm::vec3 minimum, glm::vec3 maximum) const;
    // Visit live parts in body query order, then authored part order. Returns
    // false if the visitor stopped the query. The visitor must not modify the layer.
    bool visitContacts(glm::vec3 feet, float radius, float height, float skin, ContactVisitor visitor) const;
    void appendContacts(glm::vec3 feet, float radius, float height, float skin,
                        std::vector<Contact>& contacts) const;
    void appendContacts(const CollisionBox& box, float skin, std::vector<Contact>& contacts) const;
    std::optional<GroundHit> groundAt(float x, float z, float minY, float maxY) const;
    bool blocksSight(glm::vec3 origin, glm::vec3 target) const;
    void push(glm::vec3 feet, float radius, float height, glm::vec3 velocity, float dt);
    void push(const CollisionBox& box, glm::vec3 velocity, float dt);
    std::vector<glm::vec3> debugLines(glm::vec3 minimum, glm::vec3 maximum) const;
    // Shared face-normal cube, centered at the origin with full side length 1.
    static Model unitCube();
private:
    struct ColliderPose {
        BoxPose pose;
        PropColliderShape shape;
        std::uint64_t materialId;
    };
    template<class Visit>
    bool visitColliders(glm::vec3 minimum, glm::vec3 maximum, bool physicalOnly, const Visit& visit) const;
    std::vector<ColliderPose> queryColliders(glm::vec3 minimum, glm::vec3 maximum, bool physicalOnly) const;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace viewer
