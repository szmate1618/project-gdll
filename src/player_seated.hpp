#pragma once

#include "player_rig.hpp"
#include "vehicle_seat_fit.hpp"

namespace viewer {
struct VehiclePose;
struct VehicleStrike;
// Steering is the front axle angle in radians, positive to the driver's left.
PlayerPalette seatedPlayerSkinMatrices(PlayerUpperBody body, const PlayerSeatFit& fit, bool driver, float steering = 0);
// World-space pose for either the local view or a replicated occupant.
PlayerPalette vehiclePlayerSkinMatrices(const VehiclePose& car, glm::vec3 eye, const PlayerSeatFit& fit,
                                        bool driver, glm::vec3 viewDirection, float lean,
                                        const VehicleStrike* strike = nullptr);
} // namespace viewer
