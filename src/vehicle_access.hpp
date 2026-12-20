#pragma once

#include "fps_controller.hpp"
#include "vehicle_panels.hpp"
#include <functional>
#include <string>

namespace viewer {
class VehicleLayer;
struct VehicleSeatRef { std::size_t car = 0, seat = 0; };
// A luggage space has its own reservation. It is never a seat index or a driver.
constexpr std::uint8_t vehicleTrunk = 254;
using VehicleAvailability = std::function<bool(std::size_t, std::size_t)>;

struct VehicleClimb {
    glm::vec3 outsideEye{}; // World anchor. The sill and inside end follow the chassis.
    float progress = 0;
    bool exiting = false;
    static constexpr float seconds = .85f;
};

glm::vec3 vehicleSeat(const VehicleLayer& cars, std::size_t car, std::size_t seat);
VehiclePart vehicleOpening(const VehiclePanelLayout& layout, std::size_t seat);
bool vehicleOpeningClear(const VehicleLayer& cars, VehicleSeatRef place);
std::optional<VehicleSeatRef> vehicleApproach(const VehicleLayer& cars, glm::vec3 eye,
                                            float yawDegrees, bool rear, const VehicleAvailability& available = {});
std::string vehicleEntryLabel(const VehicleLayer& cars, const VehicleSeatRef& entry);

// Shared by standalone and server authority. During a climb the opening is
// reserved, driving is disabled and only the approved path crosses the shell.
struct VehicleAccess {
    std::optional<VehicleClimb> climb;
    bool driving = false;
    bool toggleDriving(VehicleLayer& cars, VehicleSeatRef place);
    std::optional<VehicleSeatRef> board(float dt, const VehicleLayer& cars, const CollisionWorld& world,
        const FPSController& player, const FPSInput& input, const VehicleAvailability& available = {});
    std::optional<FPSState> update(float dt, VehicleLayer& cars, VehicleSeatRef place,
        const CollisionWorld& world, const FPSController& player, const FPSInput& input);
    glm::vec3 eye(const VehicleLayer& cars, VehicleSeatRef place) const;
    FPSState movement(const VehicleLayer& cars, VehicleSeatRef place, const FPSController& player, float yaw) const;
    PlayerStance stance(const VehicleLayer& cars, VehicleSeatRef place) const;
private:
    std::optional<VehicleSeatRef> target_;
    float intentSeconds_ = 0;
    bool release_ = false;
    float panelFraction_ = 0;
};
} // namespace viewer
