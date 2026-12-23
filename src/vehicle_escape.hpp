#pragma once

#include "vehicle_access.hpp"

namespace viewer {
// Landings always test the complete walking or crouching body, including the
// car itself. Only the tucked part of an approved crossing can pass its hull.
std::optional<FPSState> vehicleLanding(const CollisionWorld& world, const FPSController& player,
    glm::vec3 point, float yaw, bool jump, bool crouch = false);
bool vehiclePassageClear(const VehicleLayer& cars, std::size_t car, const CollisionWorld& world,
    glm::vec3 base, float radius, float height);

// Checks the frame and panel state only. The climb also needs a clear path and landing.
bool vehicleEscapeOpen(const VehicleLayer& cars, VehicleSeatRef place, VehicleRoute route);
std::optional<VehicleClimb> vehicleEscape(const VehicleLayer& cars, VehicleSeatRef place, VehicleRoute route,
    const CollisionWorld& world, const FPSController& player);
bool vehicleEscapeClear(const VehicleLayer& cars, VehicleSeatRef place, const CollisionWorld& world,
    const VehicleClimb& climb, float from);
glm::vec3 vehicleEscapeEye(const VehicleLayer& cars, VehicleSeatRef place, const VehicleClimb& climb);

// Sample the approved path for the existing window crawl or two-handed
// pull-up animation. This copy is never stepped by the walking controller.
FPSState vehicleTraversalPose(const VehicleLayer& cars, VehicleSeatRef place, const VehicleClimb& climb);
} // namespace viewer
