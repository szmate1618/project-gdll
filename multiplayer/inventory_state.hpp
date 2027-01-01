#pragma once
#include "protocol.hpp"
#include "ground_items.hpp"

namespace multiplayer {
// A command carries one interaction ray. Keep later gestures queued for their own ray.
std::optional<glm::vec2> takeInventoryActions(Command& command, std::vector<viewer::InventoryDragAction>& queued);
InventoryState captureInventory(const viewer::PlayerInventory& inventory, const viewer::Weapons* weapons = nullptr);
// Apply live changes while the full layout is waiting for a move to finish.
void applyInventoryQuantities(viewer::PlayerInventory& inventory, const PlayerState& player);
std::vector<GroundItemState> captureAllGround(const viewer::GroundItems& ground);
void applyCarriedWeapons(viewer::Weapons& weapons, const viewer::PlayerInventory& inventory, const PlayerState& player);
bool applyInventory(viewer::PlayerInventory& inventory, const viewer::PlayerInventory& catalog, const InventoryState& state, bool* layoutChanged = nullptr);
std::vector<GroundItemState> captureGround(const viewer::GroundItems& ground, glm::vec3 observer);
void applyGround(viewer::GroundItems& ground, const viewer::PlayerInventory& catalog, const std::vector<GroundItemState>& state);
}
