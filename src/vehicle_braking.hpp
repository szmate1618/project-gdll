#pragma once

#include "vehicle_traction.hpp"

namespace viewer {
// Per-wheel service-brake torque in N*m. At road speed, release a slipping
// supported tire and leave grip for steering. Parking and airborne braking keep
// their full holding torque. The caller enables braking only on brake input.
float vehicleBrakeTorque(const WheelTraction& traction, float radius, float maximumTorqueNm = 1400);
} // namespace viewer
