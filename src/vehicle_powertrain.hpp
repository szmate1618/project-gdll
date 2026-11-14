#pragma once

#include "vehicle_config.hpp"

namespace viewer {
struct VehiclePowertrainState {
    float rpm = 0, clutch = 0, shiftRemaining = 0;
    int gear = 1, pendingGear = 1; // -1 reverse; forward gears are one-based.
};
struct VehiclePowertrainOutput {
    float wheelTorque = 0; // Signed total N*m about the tire axles; negative is forward.
    bool brake = false;
};
float vehicleEngineTorque(const VehicleEngineConfig& config, float rpm);
float vehicleGearRatio(const VehicleTransmissionConfig& config, int gear);
// Automatic launch clutch and rev matching; no independently simulated flywheel.
// carrierSpin is the open differential's signed average rad/s relative to chassis.
VehiclePowertrainOutput advanceVehiclePowertrain(const VehicleConfig& config, VehiclePowertrainState& state,
    float carrierSpin, float throttle, bool brake, float forwardSpeed, float seconds);
// World-space N. Normal load is summed tire support force; rolling resistance
// acts only with support. Aerodynamic drag uses still air at density 1.225 kg/m^3.
glm::vec3 vehicleResistanceForce(const VehicleConfig& config, glm::vec3 velocity, float normalLoad, float seconds);
} // namespace viewer
