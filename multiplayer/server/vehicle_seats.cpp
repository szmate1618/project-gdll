#include "vehicle_seats.hpp"
#include "vehicle_player.hpp"
#include <cmath>
#include <stdexcept>

namespace multiplayer {
std::uint32_t VehicleSeats::car(std::uint32_t player) const {
    const auto it = occupants_.find(player);
    return it == occupants_.end() ? noVehicle : static_cast<std::uint32_t>(it->second.car);
}
std::uint8_t VehicleSeats::seat(std::uint32_t player) const {
    const auto it = occupants_.find(player);
    return it == occupants_.end() ? noVehicleSeat : static_cast<std::uint8_t>(it->second.seat);
}
const viewer::VehicleSeatRef* VehicleSeats::cabinSeat(std::uint32_t player) const {
    const auto it=occupants_.find(player);
    if (it==occupants_.end() || !access(player).inCabin(it->second.seat)) return nullptr;
    return &it->second;
}
bool VehicleSeats::occupied(std::size_t car) const {
    for (const auto& [id, occupied] : occupants_) {
        (void)id;
        if (occupied.car == car) return true;
    }
    return false;
}
void VehicleSeats::leave(std::uint32_t player) {
    access_.erase(player);
    const auto it = occupants_.find(player);
    if (it == occupants_.end()) return;
    const auto car=it->second.car;
    if (it->second.seat == 0) scene_.vehicles->setDriven(car, false);
    occupants_.erase(it);
    if (!occupied(car)) scene_.vehicles->setCabinOccupied(car,false);
}
const viewer::VehicleAccess& VehicleSeats::access(std::uint32_t player) const {
    return access_.at(player);
}
bool VehicleSeats::move(std::uint32_t player, float dt, const Command& command,
                        viewer::FPSController& controller, viewer::Camera& camera, bool allowEntry, viewer::VehicleUse& use) {
    auto& motion = access_[player];
    auto& cars = *scene_.vehicles;
    const auto occupied = occupants_.find(player);
    const auto available = [&](std::size_t car, std::size_t seat) {
        const auto& layout = cars.panelLayout(car);
        for (const auto& [id,other] : occupants_) {
            if (id == player || other.car != car) continue;
            if (other.seat == seat) return false;
            const auto& crossing = access(id).climb;
            if (!crossing) continue;
            if (crossing->route == viewer::VehicleRoute::across && viewer::oppositeSeat(other.seat) == seat) return false;
            if (viewer::vehicleOpening(layout,seat) == viewer::vehicleOpening(layout,other.seat)) return false;
        }
        return true;
    };
    if (occupied == occupants_.end()) {
        // Assisted entry can complete without movement input. Cancel it too,
        // while allowing a door to finish closing after a successful exit.
        if (!allowEntry && use.kind == viewer::VehicleUse::enter) use = {};
        const auto place = motion.board(dt,cars,*scene_.collision,controller,
            allowEntry ? command.movement : viewer::FPSInput{},available,&use);
        if (!place) return false;
        occupants_.emplace(player,*place);
        cars.setCabinOccupied(place->car,true);
        updateSeat(player,controller,camera);
        return true;
    }
    auto& place = occupied->second;
    if (command.toggleRadio && motion.inCabin(place.seat)) cars.toggleRadio(place.car);
    if (command.punchWindow && !use.toggleDriving && use.kind == viewer::VehicleUse::none)
        motion.punchWindow(cars,place,*scene_.collision,camera.direction());
    const auto exit = motion.update(dt,cars,place,*scene_.collision,controller,command.movement,available,&use);
    if (!exit) return false;
    controller.restoreMovement(*exit);
    leave(player);
    camera.setPosition(controller.eyePosition());
    return true;
}
void VehicleSeats::assign(std::uint32_t player, std::size_t car, std::size_t seat,
                          viewer::FPSController& controller, viewer::Camera& camera) {
    if (!tryAssign(player,car,seat,seat==0,controller,camera))
        throw std::runtime_error("Vehicle seat is unavailable");
}
bool VehicleSeats::tryAssign(std::uint32_t player, std::size_t car, std::size_t seat, bool driving,
                            viewer::FPSController& controller, viewer::Camera& camera) {
    if (occupants_.count(player) || car>=scene_.vehicles->count() ||
        seat>=scene_.vehicles->config(car).seats.size() || (driving && seat!=0)) return false;
    for (const auto& [id, occupied] : occupants_) {
        if (occupied.car != car) continue;
        const auto& crossing = access(id).climb;
        if (occupied.seat == seat ||
            (crossing && crossing->route == viewer::VehicleRoute::across && viewer::oppositeSeat(occupied.seat) == seat))
            return false;
    }
    access_[player] = {};
    if (driving) access_[player].toggleDriving(*scene_.vehicles,{car,seat});
    occupants_.emplace(player, viewer::VehicleSeatRef{car, seat});
    scene_.vehicles->setCabinOccupied(car,true);
    const auto forward = scene_.vehicles->pose(car).chassis.rotation * glm::vec3(0, 0, -1);
    camera.setOrientation(glm::degrees(std::atan2(forward.z, forward.x)), 0);
    updateSeat(player, controller, camera);
    return true;
}
void VehicleSeats::drive(std::uint32_t player, const Command& command) {
    if (seat(player) == 0 && access(player).driving)
        scene_.vehicles->drive(car(player), command.movement.forward, command.movement.right, command.movement.jump);
}
void VehicleSeats::updateSeat(std::uint32_t player, viewer::FPSController& controller, viewer::Camera& camera) const {
    const auto vehicle = car(player);
    if (vehicle == noVehicle) return;
    controller.restoreMovement(access(player).movement(*scene_.vehicles,occupants_.at(player),controller,camera.yawDegrees()));
    camera.setPosition(controller.eyePosition());
    camera.setRollDegrees(8.f * controller.lean());
}
} // namespace multiplayer
