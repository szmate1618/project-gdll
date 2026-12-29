#pragma once

#include "protocol.hpp"
#include "camera.hpp"
#include <algorithm>

namespace multiplayer {
// The local wet edge lasts only until the corresponding input resolves.
// It never spends paint or adds records to the shared layer.
struct SprayPrediction {
    viewer::SprayBrush brush;
    std::vector<std::uint64_t> inputs;
    std::vector<viewer::PaintStroke> strokes;
    bool active=false;

    void acknowledge(std::uint64_t sequence) {
        const auto end=std::upper_bound(inputs.begin(),inputs.end(),sequence);
        strokes.erase(strokes.begin(),strokes.begin()+(end-inputs.begin()));
        inputs.erase(inputs.begin(),end);
    }
    void advance(const Command& command,const PlayerState& player,const viewer::PlayerInventory& inventory,
                 const viewer::CollisionWorld& world,glm::vec3 eye) {
        const auto* can=viewer::spraySlot(player.slot) ? inventory.find(player.equippedItem) : nullptr;
        active=can && can->liquidFillLitres()>0 && command.left && command.slot==player.slot &&
            !command.cancelInteraction && !command.objectHandling && !command.crafting && !command.reload &&
            player.weaponSwitchRemaining<=0 && player.vehicle==noVehicle && !player.movement.vault && player.health>0;
        if (!active) { brush.lift(); return; }
        viewer::Camera camera;
        camera.setOrientation(command.movement.yawDegrees,command.pitch);
        if (const auto stroke=brush.sample(world,eye,camera.direction(),can->sprayColor(),tickSeconds)) {
            inputs.push_back(command.sequence);
            strokes.push_back(*stroke);
        }
    }
};
} // namespace multiplayer
