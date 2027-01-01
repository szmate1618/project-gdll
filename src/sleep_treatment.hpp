#pragma once

#include "player_injury.hpp"
#include "inventory/item_id.hpp"
#include <vector>

namespace viewer {
class PlayerHealth;
class PlayerInventory;

// A single wound above this effective pain score prevents sleep.
constexpr float sleepPainLimit = .5f;
enum class SleepBlock { None, Pain, MissingPainkillers, PersistentPain, InventoryBusy };
struct SleepTreatment {
    ItemId item{};
    std::uint64_t injury;
    Treatment treatment;
};
struct SleepTreatmentPlan {
    SleepBlock blocked = SleepBlock::None;
    std::vector<SleepTreatment> before;
    std::vector<SleepTreatment> estimatedAfter;
    unsigned missingPainkillers = 0;
};

// No mutations. Pass a duration for the drawer's estimate. The authority
// checks all sleepers again before spending anyone's supplies.
SleepTreatmentPlan planSleepTreatment(const PlayerHealth& health, const PlayerInventory& inventory,
                                       bool enabled, unsigned previewMinutes = 0);
void beginSleepTreatment(PlayerHealth& health, PlayerInventory& inventory, const SleepTreatmentPlan& plan);
// Re-evaluate the surviving wounds and remaining supplies at natural wake-up.
void finishSleepTreatment(PlayerHealth& health, PlayerInventory& inventory);
} // namespace viewer
