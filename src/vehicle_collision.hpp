#pragma once
#include "vehicle_config.hpp"
#include "box_layer.hpp"
#include <box3d/box3d.h>
#include <memory>
#include <optional>
#include <vector>

namespace viewer {
// Immutable per-type geometry. No mesh/texture or active suspension is needed
// to instantiate a parked car or a multiplayer replica.
struct VehicleCollision {
    using Hull = std::unique_ptr<b3HullData, decltype(&b3DestroyHull)>;
    struct Part {
        Hull hull;
        b3AABB bounds;
    };
    explicit VehicleCollision(const VehicleConfig& config);
    std::vector<Part> body;
    std::optional<b3AABB> coveredTailgate; // Chassis-local bounds of the rear board.
    std::vector<Hull> parkedTires;
    Hull tire;
    float radius = 0;

    // Deepest horizontal contact against the body at an intermediate pose.
    std::optional<Contact> impact(const BoxPose& pose, glm::vec3 feet, float radius,
                                  float height, float skin) const;
};

// Narrow phase for walking, prone and placement queries against native vehicle
// shapes, including tires on separate suspension bodies.
std::optional<Contact> vehicleContact(b3ShapeId shape, glm::vec3 feet, float radius, float height, float skin);
std::optional<Contact> vehicleContact(b3ShapeId shape, const CollisionBox& box, float skin);
}
