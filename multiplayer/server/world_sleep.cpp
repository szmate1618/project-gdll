#include "world.hpp"
#include "sleep_treatment.hpp"

namespace multiplayer {
namespace {
void startCare(ServerPlayer& player, const viewer::SleepTreatmentPlan& plan) {
    if (plan.before.empty()) return;
    viewer::beginSleepTreatment(player.vitals.healthState(), player.inventory, plan);
    player.controller.setMovementHealth(player.vitals.healthState());
    player.controller.setEquipmentMassKg(player.inventory.carriedMassKg());
}
}

void World::applySleepAction(std::uint32_t id, const viewer::SleepAction& action, double now) {
    if (sleepPlan_.state().guarding(id) && action.kind == viewer::SleepActionKind::Accept) {
        // A guard joining mid-session misses the group's initial checks.
        auto& player = players_.at(id);
        const auto care = viewer::planSleepTreatment(player.vitals.healthState(), player.inventory, action.treatInjuries);
        if (care.blocked == viewer::SleepBlock::None && sleepPlan_.apply(id, action, now)) {
            player.sleepDamageEvents = player.vitals.damageEvents();
            startCare(player, care);
        }
        return;
    }
    sleepPlan_.apply(id, action, now);
}

void World::beginSleep(double now) {
    const auto& group = sleepPlan_.state();
    if (group.sleeping || !group.ready() || scene_.dayNight.dayLengthSeconds <= 0) return;
    // Votes can be minutes old. Recheck everyone together and charge nobody
    // if a wound or a missing dose prevents the group from going to sleep.
    std::vector<std::pair<ServerPlayer*, viewer::SleepTreatmentPlan>> plans;
    for (const auto& member : group.participants) {
        if (member.response != viewer::SleepResponse::Accept) continue;
        auto& player = players_.at(member.player);
        auto care = viewer::planSleepTreatment(player.vitals.healthState(), player.inventory, member.treatInjuries);
        if (care.blocked != viewer::SleepBlock::None) {
            sleepPlan_.apply(member.player, {viewer::SleepActionKind::Cancel, group.revision}, now);
            return;
        }
        plans.emplace_back(&player, std::move(care));
    }
    if (!sleepPlan_.begin(now, scene_.dayNight)) return;
    for (const auto& member : group.participants) {
        auto& player = players_.at(member.player);
        player.sleepDamageEvents = player.vitals.damageEvents();
        player.sleepWatch.reset();
    }
    for (const auto& [player, care] : plans) startCare(*player, care);
}

void World::finishSleep(double now) {
    for (const auto& member : sleepPlan_.update(now)) {
        auto& player = players_.at(member.player);
        if (member.treatInjuries) {
            viewer::finishSleepTreatment(player.vitals.healthState(), player.inventory);
            player.controller.setMovementHealth(player.vitals.healthState());
        }
        if (member.replenish) player.weapons.replenishReadyAccess(player.inventory);
        player.controller.setEquipmentMassKg(player.inventory.carriedMassKg());
    }
}
} // namespace multiplayer
