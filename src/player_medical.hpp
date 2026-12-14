#pragma once

#include "player_health.hpp"
#include "inventory/player_inventory.hpp"

namespace viewer {
// Derive the effect from the owned item, never from a client-supplied effect
// or the stack name (which can change on a ground transfer).
inline std::optional<Treatment> medicalTreatment(const Item& item) {
    if (item.inventory().type != "medical" || !item.hasTag("medical")) return std::nullopt;
    if (item.hasTag("advanced_bandage")) return Treatment::AdvancedBandage;
    if (item.hasTag("bandage")) return Treatment::Bandage;
    if (item.hasTag("painkiller")) return Treatment::Painkiller;
    if (item.hasTag("splint")) return Treatment::Splint;
    return std::nullopt;
}

// Instant, like the original bandage action. Check ownership and the live
// wound together so repeat requests and interrupted moves consume nothing.
inline bool applyMedicalItem(PlayerHealth& health, PlayerInventory& inventory,
                             const std::string& itemId, std::uint64_t injury) {
    const auto* item = inventory.find(itemId);
    if (!item || inventory.held() || inventory.quantity(itemId) <= 0) return false;
    const auto treatment = medicalTreatment(*item);
    if (!treatment || !health.treat(injury, *treatment)) return false;
    return inventory.consume(itemId, 1);
}
} // namespace viewer
