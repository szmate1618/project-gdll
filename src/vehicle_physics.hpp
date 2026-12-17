#pragma once
#include "vehicle_powertrain.hpp"
#include "vehicle_layer.hpp"
#include "physics_world.hpp"
#include <box3d/box3d.h>
#include <optional>

namespace viewer {
// Internal representation owned by VehicleLayer. Parked cars have one static
// compound body; detailed cars additionally own four wheels and joints.
// The world, config and shared collision profile must outlive this object.
struct VehiclePhysics {
    VehiclePhysics(PhysicsWorld& world, const VehicleConfig& config, const VehicleCollision& collision,
                   glm::vec3 center, glm::quat orientation);
    ~VehiclePhysics();
    VehiclePhysics(const VehiclePhysics&) = delete;
    VehiclePhysics& operator=(const VehiclePhysics&) = delete;
    void activate();
    void park();
    VehiclePose pose(std::size_t index) const;
    void setPose(const VehiclePose& pose, glm::vec3 velocity);
    void setLights(bool braking, bool reversing);
    // Conservative chassis/wheel bounds over the next step, including rotation.
    // Quiet cars return no query so suspension jitter cannot wake a parked fleet.
    std::optional<b3AABB> sweptBounds(float seconds) const;
    bool canPark(float seconds);

    PhysicsWorld& world;
    const VehicleConfig& config;
    const VehicleCollision& collision;
    std::size_t type = 0;
    std::uint64_t revision = 1;
    b3BodyId body{};
    std::array<b3BodyId, 4> wheels{};
    std::array<b3JointId, 4> joints{};
    std::array<b3ShapeId, 4> tireShapes{};
    b3Filter filter{};
    std::array<b3ShapeId, 6> parkedTires{};
    std::array<WheelTraction, 4> traction{};
    std::array<glm::mat4, 4> storedWheels{};
    glm::vec3 replicatedVelocity{0};
    VehiclePowertrainState powertrain;
    float throttle = 0, steering = 0, steeringAngle = 0;
    float settlingSeconds = 0;
    bool detailed = false, driven = false, brake = true;
private:
    bool brakeLights = false, reverseLights = false;
    void attachParkedTires();
    void destroyWheels();
};
} // namespace viewer
