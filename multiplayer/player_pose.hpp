#pragma once

#include "player_seated.hpp"
#include "protocol.hpp"
#include <functional>

namespace viewer { class VehicleLayer; class BoxLayer; class GroundItems; }

namespace multiplayer {
bool gripsFirearm(const PlayerState& player);

// Borrowed for one pose sample. Resolve body-local contacts against the
// transforms of the current scene, including vehicle prediction on clients.
struct PlayerPoseSources {
    const viewer::VehicleLayer* vehicles = nullptr;
    const viewer::BoxLayer* boxes = nullptr;
    const viewer::GroundItems* items = nullptr;
    const std::vector<viewer::StairFlight>* stairs = nullptr;
    double weaponSeconds = 0;
    std::function<viewer::HandContacts(const PlayerState&)> firearmContacts{};
};

// Both the renderer and the authoritative death handoff use these pose
// solvers. Physical falls and occupants bypass gait and foot planting.
std::optional<viewer::PlayerPalette> physicalOrSeatedPose(const PlayerState& player,
    const viewer::VehicleLayer* vehicles, const viewer::PlayerSeatFits& fits);
viewer::FPSState poseMovement(const PlayerState& player, const viewer::VehicleLayer* vehicles);
viewer::PlayerPalette locomotionPalette(const PlayerState& player, viewer::PlayerLocomotionPose pose,
    viewer::PlayerUpperBody& upper, const viewer::PlayerGround& ground, const PlayerPoseSources& sources,
    float dt, bool snap, glm::vec3 displacement);
} // namespace multiplayer
