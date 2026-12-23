#pragma once

#include "model.hpp"
#include "vehicle_seat_fit.hpp"

namespace viewer {
struct VehicleConfig;
struct VehicleInterior {
    Primitive cabin; // Chassis-local trim, including the stationary column.
    Primitive wheel; // Hub-local rim, spokes and horn, +Z toward the driver.
};

// Called once per fitted asset, after paint sampling and before wheel batching.
// The supplied models are private render copies of the validated publication.
std::optional<VehicleInterior> prepareVehicleInterior(const VehicleConfig& config, std::vector<Model>& levels,
                                                      const PlayerSeatFit& seat);
}
