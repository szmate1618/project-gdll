#include "sleep_treatment.hpp"
#include "player_medical.hpp"
#include <algorithm>

namespace viewer {
namespace {
// Reserve doses only in this small working list. A preview never needs to
// copy the player's equipment, models, or storage layout.
struct Supplies {
    struct Stack { std::string id; Treatment type; int remaining; };
    std::vector<Stack> stacks;

    explicit Supplies(const PlayerInventory& inventory) {
        for (const auto& [id, item] : inventory.items())
            if (const auto type = medicalTreatment(item); type && inventory.quantity(id) > 0)
                stacks.push_back({id, *type, inventory.quantity(id)});
    }

    bool take(Treatment type, std::uint64_t wound, std::vector<SleepTreatment>& doses) {
        for (auto& stack : stacks) {
            if (stack.type != type || !stack.remaining) continue;
            --stack.remaining;
            doses.push_back({stack.id, wound, type});
            return true;
        }
        return false;
    }
};

// Injury records are in acquisition order. Keep the oldest first on ties.
std::vector<const PlayerInjury*> priority(const PlayerHealth& health, Treatment treatment) {
    std::vector<const PlayerInjury*> wounds;
    for (const auto& wound : health.injuries())
        if (wound.canTreat(treatment)) wounds.push_back(&wound);
    const auto score = [treatment](const PlayerInjury& wound) -> double {
        if (treatment == Treatment::Splint) return wound.weakness();
        return wound.bloodLossPerHour();
    };
    std::stable_sort(wounds.begin(), wounds.end(), [&](const auto* a, const auto* b) {
        return score(*a) > score(*b);
    });
    return wounds;
}

std::vector<SleepTreatment> remainingCare(const PlayerHealth& health, Supplies& supplies) {
    std::vector<SleepTreatment> doses;
    if (health.health() <= 0) return doses;
    for (const auto* wound : priority(health, Treatment::Splint))
        if (!supplies.take(Treatment::Splint, wound->id(), doses)) break;
    if (health.canTakePainkiller()) supplies.take(Treatment::Painkiller, 0, doses);
    return doses;
}
void apply(PlayerHealth& health, PlayerInventory& inventory, const std::vector<SleepTreatment>& doses) {
    for (const auto& dose : doses) applyMedicalItem(health, inventory, dose.item, dose.injury);
}
} // namespace

SleepTreatmentPlan planSleepTreatment(const PlayerHealth& health, const PlayerInventory& inventory,
                                       bool enabled, unsigned previewMinutes) {
    if (health.injuries().empty() || health.health() <= 0) return {};
    const auto tooPainful = [](const PlayerHealth& player) {
        return std::any_of(player.injuries().begin(), player.injuries().end(), [&](const auto& wound) {
            return wound.bodyPart() != InjuryBodyPart::None && player.effectivePain(wound) > sleepPainLimit;
        });
    };
    if (!enabled) {
        if (tooPainful(health)) return {SleepBlock::Pain, {}, {}};
        return {};
    }
    if (inventory.held()) return {SleepBlock::InventoryBusy, {}, {}};

    SleepTreatmentPlan plan;
    Supplies supplies(inventory);
    for (const auto* wound : priority(health, Treatment::Bandage)) {
        if (!supplies.take(Treatment::Bandage, wound->id(), plan.before) &&
            !supplies.take(Treatment::AdvancedBandage, wound->id(), plan.before)) break;
    }

    // Test the whole player after each dose so several wounds share the
    // same relief. Count any shortfall before spending anyone's supplies.
    auto expected = health;
    unsigned missing = 0;
    while (tooPainful(expected)) {
        if (!expected.takePainkiller()) return {SleepBlock::PersistentPain, {}, {}};
        if (!supplies.take(Treatment::Painkiller, 0, plan.before)) ++missing;
    }
    if (missing) return {SleepBlock::MissingPainkillers, {}, {}, missing};
    if (previewMinutes) {
        for (const auto& dose : plan.before)
            if (dose.treatment != Treatment::Painkiller) expected.treat(dose.injury, dose.treatment);
        // One simulation second per game minute, independent of world speed.
        expected.advance(previewMinutes, {0, 1440}, true);
        plan.estimatedAfter = remainingCare(expected, supplies);
    }
    return plan;
}
void beginSleepTreatment(PlayerHealth& health, PlayerInventory& inventory, const SleepTreatmentPlan& plan) {
    if (plan.blocked == SleepBlock::None) apply(health, inventory, plan.before);
}
void finishSleepTreatment(PlayerHealth& health, PlayerInventory& inventory) {
    Supplies supplies(inventory);
    apply(health, inventory, remainingCare(health, supplies));
}
} // namespace viewer
