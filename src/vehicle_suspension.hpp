#pragma once

#include "vehicle_config.hpp"
#include <box3d/types.h>

namespace viewer {
glm::vec3 vehicleChassisCenterOfMass(const VehicleConfig& config);
// Static support mass in kg, including the wheel, in wheel-index order.
float vehicleWheelSupportMass(const VehicleConfig& config, std::size_t wheel);
// Sets a chassis-local anchor, spring, and limits for the desired loaded ride pose.
// Chassis inertia is about its COM; the wheel's joint anchor is at its center.
void configureVehicleSuspension(b3WheelJointDef& joint, const VehicleConfig& config,
                               const b3MassData& chassis, std::size_t wheel, float gravity);
} // namespace viewer
