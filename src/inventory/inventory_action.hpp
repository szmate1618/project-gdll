#pragma once

#include "item_id.hpp"
#include <string>
#include <cstdint>
#include <glm/vec2.hpp>
#include <optional>

namespace viewer {
// User inventory and shortcut operations replayed on the authoritative server.
// Timed completions and displaced items follow from these operations.
enum class InventoryDragActionKind { PickUp, Rotate, Drop, Cancel, DropGround, TakeGround, HandPickUp, HandStore, HandRelease, TreatInjury,
    PickUpBackpack, EquipGround, DiscardEquipped, HandGrabWorld, HandEndDrag, SetGripBegin, AssignShortcut, SwapShortcuts };
struct InventoryDragAction {
    InventoryDragActionKind kind = InventoryDragActionKind::Cancel;
    ItemId item = 0;
    std::string storage;
    int x = 0, y = 0, turns = 0;
    std::uint64_t ground = 0;
    std::uint64_t injury = 0; // Stable wound ID, or zero for player-wide pain relief.
    // Local HUD input in window fractions. Multiplayer sends the resulting command ray.
    std::optional<glm::vec2> releasePointer{};
    std::string skill{}; // AssignShortcut only, mutually exclusive with item.
};
} // namespace viewer
