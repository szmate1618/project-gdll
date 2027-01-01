#pragma once

#include "inventory/crafted_item.hpp"
#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace viewer {
class PlayerInventory;
struct GroundItemPose;

// Body-independent records shared by dormant interiors, checkpoints and replicas.
// Native items only need a prototype and instance overrides. Positions are world metres.
struct GroundPanelState {
    glm::vec3 center{0};
    glm::quat rotation{1,0,0,0};
};
struct GroundItemState {
    std::uint64_t id = 0;
    ItemId item = 0;
    std::string prototype;
    std::uint32_t quantity = 0, loaded = 0;
    float readyAt = 0;
    std::uint8_t slot = 255; // 255 has no combat weapon state (ammo/equipment).
    glm::vec3 center{0}, halfExtents{.1f};
    glm::quat rotation{1,0,0,0};
    std::vector<GroundPanelState> panels{}; // Empty, or 36 canonical canopy panels.
    std::optional<viewer::CraftedItemData> crafted{};
    std::optional<float> liquidFillLitres{};
    std::optional<viewer::ItemTagState> tagState{};
    ItemId sourceStack = 0; // Return target for a split unit, kept by the authority only.
};

GroundItemState captureGroundItem(const GroundItemPose& pose);
GroundItemPose restoreGroundItem(const PlayerInventory& catalog, const GroundItemState& state);
Item restoreItemDefinition(const PlayerInventory& catalog, ItemId id, const std::string& prototype,
                           const std::optional<CraftedItemData>& crafted);
} // namespace viewer
