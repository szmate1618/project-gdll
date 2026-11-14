#pragma once

#include "vehicle_config.hpp"
#include <array>

namespace viewer {
// FL/FR/RL/RR signed spin rates relative to the chassis, in rad/s about each
// wheel's actual axle. Negative rotation drives the car forward.
// An ideal open driveline shares torque equally among the driven wheels and
// governs their average speed. AWD includes an open center differential.
// totalTorqueLimit is the whole driveline's nonnegative wheel-side N*m budget.
std::array<float, 4> vehicleDriveTorques(const VehicleConfig& config,
                                      const std::array<float, 4>& spinRates,
                                      float targetSpinRate, float totalTorqueLimit, float seconds);
} // namespace viewer
