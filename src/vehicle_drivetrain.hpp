#pragma once

#include "vehicle_config.hpp"
#include <array>

namespace viewer {
// FL/FR/RL/RR signed spin rates relative to the chassis, in rad/s about each
// wheel's actual axle. Negative rotation drives the car forward.
float vehicleDrivenSpinRate(const VehicleConfig& config, const std::array<float, 4>& spinRates);
// An ideal open driveline shares signed wheel-side torque (N*m) equally among
// driven wheels. AWD includes an open center differential.
std::array<float, 4> vehicleDriveTorques(const VehicleConfig& config, float totalTorque);
} // namespace viewer
