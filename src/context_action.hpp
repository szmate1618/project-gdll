#pragma once

#include "vehicle_access.hpp"

namespace viewer {
class Camera;
class DoorLayer;
class PlayerInteraction;

VehicleUse seatAction(const Camera& camera, const CollisionWorld& world, VehicleSeatRef seat, bool driving);

// A single press selects one physical leaf. Only the authority advances the
// action. Other players see the ordinary door, sash, panel and climb states.
class ContextAction {
public:
    using Blocked = std::function<bool(const ContextAction&)>;

    // Returns a newly operated building door for latch sound feedback.
    std::optional<std::size_t> update(float dt, bool pressed, const Camera& camera, DoorLayer& doors,
        const CollisionWorld& world, PlayerInteraction& hands, bool rear, std::optional<VehicleSeatRef> seat = {},
        bool driving = false, const Blocked& blocked = {});
    bool conflicts(const PlayerInteraction& hands, const ContextAction& other) const;
    static std::string prompt(const Camera& camera, const DoorLayer& doors, const CollisionWorld& world, bool rear,
                              const VehicleAvailability& available = {});
    // A seated hand can operate only the adjacent door. A held drag retains
    // that leaf even as it swings away from the original ray.
    void dragSeatDoor(const Camera& camera, const CollisionWorld& world, VehicleSeatRef seat,
                      bool held, glm::vec2 pixels);
    VehicleUse vehicle;
private:
    std::optional<std::size_t> door_;
    std::optional<std::uint32_t> window_;
    float targetDegrees_ = 0, remaining_ = 0;
    bool heldBy(const PlayerInteraction& hands) const;
    void select(const Camera& camera, const DoorLayer& doors, const CollisionWorld& world, bool rear);
};
} // namespace viewer
