#include "prediction.hpp"
#include "vehicle_player.hpp"
#include <algorithm>
#include <stdexcept>

namespace multiplayer {
void Prediction::move(const Pending& input, const viewer::CollisionWorld& collision, bool emitNoise) {
    // A shared-world solve cannot be replayed as walking. Keep queuing
    // commands (including X release) for the authority during the tumble.
    if (physical_) return;
    const auto& command = input.command;
    if (vehicle_ == noVehicle) {
        controller_.update(tickSeconds, command.movement, collision, emitNoise);
        controller_.spendCombatStamina(input.craftedCost);
        return;
    }
    const auto* cars = collision.vehicles();
    const bool submerged = cars && vehicle_ < cars->count() &&
        viewer::vehicleMouthSubmerged(*cars, vehicle_, controller_.eyePosition());
    controller_.updateSeated(tickSeconds, command.movement, collision, submerged);
}

Command Prediction::advance(Command command, const viewer::CollisionWorld& collision, float craftedCost) {
    if (!ready_) throw std::logic_error("Cannot predict before receiving spawn state");
    if (pending_.size() >= commandLimit) throw std::logic_error("Prediction command window is full");
    command.movement.pitchDegrees = command.pitch;
    command.sequence = ++sequence_;
    pending_.push_back({command, craftedCost});
    previousEye_ = eye();
    move(pending_.back(), collision, true);
    return command;
}
void Prediction::reconcile(const PlayerState& state, const viewer::CollisionWorld& collision) {
    if (state.resolved > sequence_ || state.resolved < resolved_) throw std::runtime_error("Invalid server command acknowledgement");
    const auto before = eye();
    const bool walking = ready_ && !physical_ && !state.physical && vehicle_ == noVehicle && state.vehicle == noVehicle;
    resolved_ = state.resolved;
    auto movement = state.movement;
    movement.attributes = state.attributes;
    controller_.restoreMovement(movement);
    vehicle_ = state.vehicle;
    physical_ = bool(state.physical);
    while (!pending_.empty() && pending_.front().command.sequence <= resolved_) pending_.pop_front();
    // A retry can discard commands that never reached the server. With
    // nothing left to resend, the next input must follow the server's ack.
    if (pending_.empty()) sequence_ = resolved_;
    // Replay movement and committed costs without firing another attack.
    for (const auto& input : pending_) move(input, collision, false);
    const auto correction = eye() - before;
    // Translate both endpoints together so the session's visual correction
    // cancels the same error at every alpha. Replays are not new render steps.
    if (walking && glm::length(correction) < 2) previousEye_ += correction;
    else previousEye_ = eye(); // Spawn, teleport, or change of vehicle seat.
    ready_ = true;
}
glm::vec3 Prediction::presentedEye(float alpha) const {
    return glm::mix(previousEye_, eye(), std::clamp(alpha, 0.f, 1.f));
}
Commands Prediction::commandsToSend() const {
    Commands result;
    for (const auto& c : pending_) {
        if (result.commands.size() == 31) break;
        result.commands.push_back(c.command);
    }
    if (pending_.size() > 31) result.commands.push_back(pending_.back().command);
    return result;
}
} // namespace multiplayer
