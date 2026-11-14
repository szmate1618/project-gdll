#pragma once
#include "vehicle_config.hpp"
#include "vehicle_traction.hpp"
#include <array>

namespace viewer {
struct VehicleCorneringAssist {
    float yawAcceleration = 0; // rad/s^2 about world up; positive turns left.
    glm::vec3 localAcceleration{0}; // m/s^2, perpendicular to horizontal velocity.
};
// Arcade assistance for sharper, sliding road corners.
// Velocity is chassis-local, X right/Y up/-Z forward. This helps sustained
// road-speed steering and brake turns; tire contact still supplies base grip.
VehicleCorneringAssist vehicleCorneringAssist(const VehicleConfig& config, float steeringAngle,
    glm::vec3 localVelocity, float yawRate, bool braking, const std::array<WheelTraction, 4>& tires);
} // namespace viewer
