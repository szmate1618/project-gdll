#pragma once
#include "scene.hpp"
#include "camera.hpp"
#include "vehicle_player.hpp"
#include <map>

namespace multiplayer {
// Server-only ownership of distinct (car, seat) pairs. Physics and seat geometry are shared
// with single-player; clients may only request seat transitions and controls.
class VehicleSeats {
public:
    explicit VehicleSeats(Scene& scene) : scene_(scene) {}
    std::uint32_t car(std::uint32_t player) const;
    std::uint8_t seat(std::uint32_t player) const;
    const viewer::VehicleSeatRef* cabinSeat(std::uint32_t player) const;
    bool occupied(std::size_t car) const; // Any driver or passenger reserves the car against grid reset.
    bool move(std::uint32_t player, float dt, const Command& command,
              viewer::FPSController& controller, viewer::Camera& camera, bool allowEntry, viewer::VehicleUse& use);
    const viewer::VehicleAccess& access(std::uint32_t player) const;
    // Explicit authored driver/passenger placement, with the same ownership rules.
    void assign(std::uint32_t player, std::size_t car, std::size_t seat,
                viewer::FPSController& controller, viewer::Camera& camera);
    // A saved seat may no longer be free. Failure leaves both players untouched.
    bool tryAssign(std::uint32_t player, std::size_t car, std::size_t seat, bool driving,
                   viewer::FPSController& controller, viewer::Camera& camera);
    void leave(std::uint32_t player);
    void drive(std::uint32_t player, const Command& command);
    void updateSeat(std::uint32_t player, viewer::FPSController& controller, viewer::Camera& camera) const;
private:
    Scene& scene_;
    std::map<std::uint32_t, viewer::VehicleSeatRef> occupants_;
    std::map<std::uint32_t, viewer::VehicleAccess> access_;
};
} // namespace multiplayer
