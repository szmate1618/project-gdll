#pragma once

#include "door_geometry.hpp"
#include "door_config.hpp"
#include "noise.hpp"
#include <memory>
#include <optional>

struct b3BodyId;

namespace viewer {
class PhysicsWorld;
struct DoorDrawPose { std::size_t draw; glm::mat4 transform; };
struct DoorCollider {
    glm::vec3 center, halfExtents;
    glm::quat rotation;
    std::size_t door = 0;
};
struct DoorRayHit {
    std::size_t door;
    glm::vec3 point, localPoint; // World meters and body-local meters, respectively.
    float distance;
};
struct DoorPointState { glm::vec3 point, velocity; }; // World meters and m/s.
struct DoorRestraintState {
    float maxFlexMeters = .01f; // Elastic allowance plus permanent stretch, in free-edge meters.
    bool broken = false;
};

// Owns door bodies and static hinge anchors in a shared simulation. Panels stay
// closed until activated by proximity or force; activated bodies can sleep.
// A spring-backed closed stop allows configurable reverse travel at the free edge.
class DoorLayer {
public:
    // Replicas follow authoritative restraint state instead of deriving local damage.
    DoorLayer(std::vector<DoorPanel> panels, std::shared_ptr<PhysicsWorld> world,
              DoorConfig config = {}, bool replica = false);
    ~DoorLayer();
    DoorLayer(const DoorLayer&) = delete;
    DoorLayer& operator=(const DoorLayer&) = delete;
    std::size_t count() const; // Stable ID capacity; includes unloaded runtime slots.
    std::size_t activeCount() const;
    // Stable panel IDs; borrowed view invalidated by further activation.
    const std::vector<std::size_t>& activeDoors() const;
    // Active doors plus inactive doors with permanent damage, including unloaded interiors.
    std::vector<std::size_t> checkpointDoors() const;
    const DoorPanel& panel(std::size_t door) const; // Immutable closed geometry; stable door index.
    // Reserve stable IDs without geometry/bodies. Runtime panels use draw == SIZE_MAX
    // and are rendered by their owning streamed layer, rather than scene poses().
    std::size_t reserveRuntimeDoors(std::size_t count);
    bool present(std::size_t door) const;
    bool ownsBody(std::size_t door, b3BodyId body) const;
    void installRuntimeDoor(std::size_t door, const DoorPanel& panel);
    void evictRuntimeDoor(std::size_t door);
    void activateNear(glm::vec3 position, float radius = 32);
    // World-space forces in N, impulses in N*s, application points in meters.
    // Force applies to the next physics step; continuous force must be reapplied.
    void applyForce(std::size_t door, glm::vec3 force, glm::vec3 point);
    // Short, contact-confirmed follow-through in N for the next solve.
    // A hard blow can accelerate yielding only under actual hinge overload.
    void applyBashForce(std::size_t door, glm::vec3 force, glm::vec3 point);
    void applyImpulse(std::size_t door, glm::vec3 impulse, glm::vec3 point);
    // Bounded hinge assistance in radians/s for the next fixed solve only.
    void swing(std::size_t door, float radiansPerSecond);
    float angle(std::size_t door) const; // Radians: zero closed, positive outward.
    glm::mat4 transform(std::size_t door) const;
    // Apply a server angle without advancing local physics; radians, positive outward.
    void setAngle(std::size_t door, float radians);
    DoorRestraintState restraint(std::size_t door) const;
    // Merge permanent authoritative damage, including for nonresident reserved doors.
    void setRestraint(std::size_t door, DoorRestraintState state);
    void reset(); // Fresh mission: close doors and restore intact restraints, preserving stable IDs.
    // Read after PhysicsWorld::step(). Only active panels need renderer updates.
    std::vector<DoorDrawPose> poses() const;
    // Conservative spatial query over hinge sweeps. Returns current Box3D body
    // poses, or the identical closed box for panels not yet activated.
    std::vector<DoorCollider> colliders(glm::vec3 minimum, glm::vec3 maximum) const;
    // Nearest current panel box on a finite ray. Does not activate bodies.
    std::optional<DoorRayHit> raycast(glm::vec3 origin, glm::vec3 direction, float reach) const;
    DoorPointState pointState(std::size_t door, glm::vec3 localPoint) const;
    // Authoritative fixed-step events, independent of audio and camera visibility.
    // Slams alert AI and players; broken restraints alert players only.
    std::vector<NoiseEvent> takeNoises();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace viewer
