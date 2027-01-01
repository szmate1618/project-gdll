#pragma once
#include "vehicle_powertrain.hpp"
#include "vehicle_layer.hpp"
#include "physics_world.hpp"
#include <box3d/box3d.h>
#include <optional>

namespace viewer {
// Internal representation owned by VehicleLayer. Parked cars have one static
// compound body. Detailed cars have four suspension points and four or six tires.
// The world, config and shared collision profile must outlive this object.
struct VehiclePhysics {
    VehiclePhysics(PhysicsWorld& world, const VehicleConfig& config, const VehicleCollision& collision,
                   glm::vec3 center, glm::quat orientation);
    ~VehiclePhysics();
    VehiclePhysics(const VehiclePhysics&) = delete;
    VehiclePhysics& operator=(const VehiclePhysics&) = delete;
    void activate();
    void park();
    bool cabinHasContents() const;
    void setCabinContacts(bool enabled);
    VehiclePose pose(std::size_t index) const;
    std::array<WheelTraction, 4> suspensionTraction() const;
    void setPose(const VehiclePose& pose, glm::vec3 velocity, glm::vec3 angularVelocity);
    void setLights(bool braking, bool reversing);
    void setPanels(const VehiclePanels& state);
    VehiclePart openPanel(b3ShapeId shape) const;
    // Conservative chassis/wheel bounds over the next step, including rotation.
    // Quiet cars return no query so suspension jitter cannot wake a parked fleet.
    std::optional<b3AABB> sweptBounds(float seconds) const;
    bool canPark(float seconds);
    struct WaterContact {
        std::array<float, 6> grip{1,1,1,1,1,1};
        bool floating = false, changing = false;
    };
    WaterContact applyWater(float seconds, const WaterWorld* surfaces, float gravity);

    PhysicsWorld& world;
    const VehicleConfig& config;
    const VehicleCollision& collision;
    std::size_t type = 0;
    std::uint64_t revision = 1;
    b3BodyId body{};
    std::array<b3BodyId, 6> wheels{};
    std::array<b3JointId, 6> joints{}; // Wheel joint, or spin hinge on a tandem carrier.
    std::array<b3ShapeId, 6> tireShapes{};
    std::array<b3BodyId, 2> bogies{}; // Ural only, one sliding carrier on each side.
    b3Filter filter{};
    std::array<b3ShapeId, 6> parkedTires{};
    std::array<glm::vec3, 6> parkedAxles{};
    std::array<WheelTraction, 6> traction{};
    std::array<glm::mat4, 4> storedWheels{};
    glm::vec3 replicatedVelocity{0}, replicatedAngularVelocity{0};
    VehiclePowertrainState powertrain;
    VehicleDamage damage;
    VehiclePanels panels;
    // Transient authority-side wear. Only broken panes replicate and persist.
    std::array<std::uint8_t, partIndex(VehiclePart::None)-partIndex(VehiclePart::LeftGlass)> swipeHits{};
    bool radioOn = false;
    VehicleWaterState water;
    float intakeSeconds = 0, recoverySeconds = 0;
    float hotSeconds = 0; // Accumulated time under power with a crushed radiator.
    float throttle = 0, steering = 0, steeringAngle = 0;
    float settlingSeconds = 0;
    bool detailed = false, driven = false, brake = true;
private:
    std::vector<b3ShapeId> cabinSolids, cabinSurfaces;
    bool brakeLights = false, reverseLights = false;
    std::array<b3ShapeId, 5> openPanels{};
    void attachParkedTires();
    void fitParkedTires(glm::vec3 center, glm::quat orientation);
    void createBogie(std::size_t station, float gravity);
    void destroyWheels();
};
// Read-only Box3D pre-solve filter for attacking forearms against a car shell.
bool vehicleSwipeContact(b3ShapeId a, b3ShapeId b, b3Pos point, b3Vec3 normal, void*);
} // namespace viewer
