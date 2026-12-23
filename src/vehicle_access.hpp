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

enum class VehicleRoute : std::uint8_t { normal, across, door, sideWindow, endWindow };
struct VehicleClimb {
    glm::vec3 outsideEye{}; // World anchor. The sill and inside end follow the chassis.
    float progress = 0;
    bool exiting = false;
    VehicleRoute route = VehicleRoute::normal;
    static constexpr float seconds = .85f;
    bool emergency() const { return route >= VehicleRoute::door; }
    float duration() const { return emergency() ? 1.45f : seconds; }
};

struct VehicleStrike {
    glm::vec3 localHit{}; // Relative to the chassis, so the fist follows the car.
    VehiclePart pane = VehiclePart::None;
    float progress = 0;
    static constexpr float seconds = .48f, contact = .42f, reach = .82f;
};

// Seats are ordered left, right in each row. During a transfer both are reserved.
constexpr std::size_t oppositeSeat(std::size_t seat) { return seat ^ 1u; }
glm::vec3 vehicleCabinEye(const VehicleConfig& config, std::size_t seat, float transfer = 0);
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
    std::optional<VehicleStrike> strike;
    bool driving = false;
    bool toggleDriving(VehicleLayer& cars, VehicleSeatRef place);
    bool punchWindow(const VehicleLayer& cars, VehicleSeatRef place, const CollisionWorld& world, glm::vec3 aim);
    std::optional<VehicleSeatRef> board(float dt, const VehicleLayer& cars, const CollisionWorld& world,
        const FPSController& player, const FPSInput& input, const VehicleAvailability& available = {});
    // A seat transfer commits to place only after the crossing succeeds.
    std::optional<FPSState> update(float dt, VehicleLayer& cars, VehicleSeatRef& place,
        const CollisionWorld& world, const FPSController& player, const FPSInput& input,
        const VehicleAvailability& available = {});
    glm::vec3 eye(const VehicleLayer& cars, VehicleSeatRef place) const;
    FPSState movement(const VehicleLayer& cars, VehicleSeatRef place, const FPSController& player, float yaw) const;
    PlayerStance stance(const VehicleLayer& cars, VehicleSeatRef place) const;
private:
    enum class Intent { none, outward, across, close, endWindow };
    Intent intent_ = Intent::none;
    std::optional<FPSState> moveInside(float dt, VehicleLayer& cars, VehicleSeatRef place,
        const CollisionWorld& world, const FPSController& player, const FPSInput& input,
        const VehicleAvailability& available);
    std::optional<VehicleSeatRef> target_;
    float intentSeconds_ = 0;
    bool release_ = false;
    float panelFraction_ = 0;
};
} // namespace viewer
