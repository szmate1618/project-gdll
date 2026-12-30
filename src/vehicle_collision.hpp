#pragma once
#include "vehicle_config.hpp"
#include "vehicle_panels.hpp"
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
        bool enclosesCabin = false;
    };
    struct Cabin {
        // Inside faces in chassis-local metres. Only loose props and ragdolls
        // use the fitted surfaces in place of the enclosing body hulls.
        glm::vec3 minimum, maximum, overflowDeck;
        float underside;
        std::vector<Hull> surfaces;
    };
    explicit VehicleCollision(const VehicleConfig& config);
    VehiclePanelLayout panels;
    std::vector<Part> body;
    std::optional<Cabin> cabin;
    std::optional<b3AABB> coveredTailgate; // Chassis-local bounds of the rear board.
    struct Tire {
        std::size_t suspension; // FL, FR, RL, RR. Tandem axles share the rear stations.
        float offsetZ;         // From the suspension center, in chassis meters.
        Hull parked;
        float share() const { return offsetZ == 0 ? 1.f : .5f; }
    };
    std::vector<Tire> tires;
    Hull tire;
    float radius = 0;

    std::optional<Contact> capsuleImpact(const BoxPose& pose, glm::vec3 a, glm::vec3 b, float radius,
                                         glm::vec3* impactCenter = nullptr) const;
    // Deepest horizontal contact against the body at an intermediate pose.
    std::optional<Contact> impact(const BoxPose& pose, glm::vec3 feet, float radius,
                                  float height, float skin, glm::vec3* impactCenter = nullptr) const;
};

// Narrow phase for walking, prone and placement queries against native vehicle
// shapes, including tires on separate suspension bodies.
std::optional<Contact> vehicleContact(b3ShapeId shape, glm::vec3 feet, float radius, float height, float skin);
std::optional<Contact> vehicleContact(b3ShapeId shape, const CollisionBox& box, float skin);
}
