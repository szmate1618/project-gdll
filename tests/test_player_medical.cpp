#include "player_medical.hpp"
#include "player_vitals.hpp"
#include "sleep_treatment.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/inventory_drag.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void sleepCare() {
    using namespace viewer;
    auto inventory = loadPlayerInventory(VIEWER_ITEM_ROOT);
    inventory.setQuantity("bandages", 1);
    inventory.setQuantity("advanced_bandages", 1);
    inventory.setQuantity("splints", 1);
    PlayerHealth patient;
    const auto oldCut = patient.addInjury({InjuryBodyPart::LeftHand, InjuryType::Cut, .04, .2, .15, {true}});
    const auto bite = patient.addInjury({InjuryBodyPart::LeftFoot, InjuryType::Puncture, .08, .9, .3, {true}});
    patient.addInjury({InjuryBodyPart::RightHand, InjuryType::Cut, .05, .75, .1, {true}});
    const auto ankle = patient.addInjury({InjuryBodyPart::RightAnkle, InjuryType::Sprain, .06, .4, .8});
    require(planSleepTreatment(patient, inventory, false).blocked == SleepBlock::Pain,
            "Pain above the limit must block untreated sleep");
    inventory.setQuantity("painkillers", 0);
    const auto blocked = planSleepTreatment(patient, inventory, true);
    beginSleepTreatment(patient, inventory, blocked);
    require(blocked.blocked == SleepBlock::MissingPainkillers && inventory.quantity("bandages") == 1 &&
            patient.injuries()[1].modifiers().bleeding, "An impossible sleep must spend nothing");
    inventory.setQuantity("painkillers", 2);
    const auto plan = planSleepTreatment(patient, inventory, true, 30);
    require(plan.blocked == SleepBlock::None && plan.before.size() == 3 &&
            plan.before[0].injury == bite && plan.before[0].treatment == Treatment::Bandage &&
            plan.before[1].injury == oldCut && plan.before[1].treatment == Treatment::AdvancedBandage &&
            plan.before[2].injury == 0 && plan.before[2].treatment == Treatment::Painkiller,
            "Prioritize fastest bleed, oldest tie, standard dressings and one player-wide dose");
    require(plan.estimatedAfter.size() == 1 && plan.estimatedAfter.front().injury == ankle &&
            inventory.quantity("painkillers") == 2 && !patient.painRelief(),
            "The preview should reserve only one splint for the weakest limb without mutations");
    beginSleepTreatment(patient, inventory, plan);
    require(inventory.quantity("painkillers") == 1 && inventory.quantity("splints") == 1 &&
            patient.injuries()[2].modifiers().bleeding && !patient.injuries()[1].modifiers().bleeding &&
            planSleepTreatment(patient, inventory, false).blocked == SleepBlock::None,
            "Start care must address both painful injuries with a single dose and leave the last cut bleeding");
    patient.advance(25, {}, true);
    finishSleepTreatment(patient, inventory);
    require(inventory.quantity("painkillers") == 1 && inventory.quantity("splints") == 0 &&
            patient.injuries()[3].modifiers().splinted, "An active dose must not be repeated at wake-up");

    auto supplies = loadPlayerInventory(VIEWER_ITEM_ROOT);
    PlayerHealth mild;
    mild.attributes().setPainTolerance(.5f);
    mild.addInjury({InjuryBodyPart::LeftWrist, InjuryType::Abrasion, .01, .59, .1});
    const auto shortRest = planSleepTreatment(mild, supplies, true, 30);
    const auto longRest = planSleepTreatment(mild, supplies, true, 540);
    require(shortRest.blocked == SleepBlock::None && shortRest.before.empty() && shortRest.estimatedAfter.size() == 2 &&
            longRest.estimatedAfter.empty(), "Account for pain tolerance and injuries that will heal during sleep");
    auto shortNap = mild;
    auto napSupplies = supplies;
    shortNap.advance(25, {}, true);
    finishSleepTreatment(shortNap, napSupplies);
    require(shortNap.painRelief() == .5f && napSupplies.quantity("painkillers") == 2 &&
            napSupplies.quantity("splints") == 1 && shortNap.injuries().front().modifiers().splinted,
            "A short sleep should defer a nonessential dose and splint until waking");
    mild.advance(450, {}, true);
    finishSleepTreatment(mild, supplies);
    require(mild.injuries().empty() && supplies.quantity("painkillers") == 3 && supplies.quantity("splints") == 2,
            "A healed injury cannot consume medication on waking");
}
}
int main() {
    try {
        using namespace viewer;
        sleepCare();
        auto inventory = loadPlayerInventory(VIEWER_ITEM_ROOT);
        require(inventory.quantity("bandages") == 4 && inventory.find("bandages")->inventory().type == "medical",
                "The starter inventory must carry four medical bandages");
        PlayerVitals player;
        player.applyDamage(.1f, InjuryBodyPart::LeftForearm);
        player.applyDamage(.2f, InjuryBodyPart::RightKnee);
        auto& medical = player.healthState();
        const auto first = medical.injuries()[0].id(), second = medical.injuries()[1].id();
        const float health = player.health();
        require(!applyMedicalItem(medical, inventory, "pistol", first) && !applyMedicalItem(medical, inventory, "bandages", 999),
                "Wrong items and stale wounds cannot consume supplies");
        InventoryDrag drag(inventory);
        require(drag.pickUp("bandages"), "Bandage stack must be movable");
        require(!applyMedicalItem(medical, inventory, "bandages", first), "An unfinished storage transaction must block treatment");
        drag.cancel();
        require(applyMedicalItem(medical, inventory, "bandages", first) && inventory.quantity("bandages") == 3 && player.bleeding(),
                "Treatment must consume one dressing and stop only the selected wound");
        require(player.health() == health && !applyMedicalItem(medical, inventory, "bandages", first) && inventory.quantity("bandages") == 3,
                "Repeat requests must neither heal damage nor consume another dressing");
        require(applyMedicalItem(medical, inventory, "bandages", second) && !player.bleeding(), "Treating every wound stops blood loss");
        inventory.setQuantity("bandages", 0); player.applyDamage(.1f, InjuryBodyPart::LeftHand);
        require(!applyMedicalItem(medical, inventory, "bandages", medical.injuries().back().id()) && player.bleeding(),
                "Empty supplies must leave the wound bleeding");
        const auto hand = medical.injuries().back().id();
        const float untreated = player.health();
        require(!applyMedicalItem(medical, inventory, "painkillers", hand) &&
                applyMedicalItem(medical, inventory, "painkillers", 0) &&
                medical.feltPain(medical.injuries().back()) == 0 && medical.injuries().back().weakness() == .15f &&
                !applyMedicalItem(medical, inventory, "painkillers", 0) && inventory.quantity("painkillers") == 2,
                "A dose must target the player once without changing weakness");
        require(applyMedicalItem(medical, inventory, "splints", hand) && medical.injuries().back().weakness() == .075f &&
                medical.injuries().back().pain() == .3f && player.bleeding() &&
                !applyMedicalItem(medical, inventory, "splints", hand) && inventory.quantity("splints") == 1,
                "A splint must halve only limb weakness and leave bleeding alone");
        require(applyMedicalItem(medical, inventory, "advanced_bandages", hand) && player.health() == untreated &&
                !player.bleeding() && !applyMedicalItem(medical, inventory, "advanced_bandages", first) &&
                !applyMedicalItem(medical, inventory, "advanced_bandages", hand) && inventory.quantity("advanced_bandages") == 1,
                "Advanced dressings stop bleeding without instantly healing or stacking with other dressings");
        medical.advance(800, {}, false);
        require(std::abs(medical.feltPain(medical.injuries().back()) - .15f) < 1e-6f &&
                std::abs(medical.injuries().back().weakness() - .0375f) < 1e-6f,
                "Treated scores must continue healing proportionally");
        medical.advance(1600, {}, false);
        require(medical.injuries().empty() && !applyMedicalItem(medical, inventory, "splints", second) &&
                inventory.quantity("splints") == 1, "A healed wound must reject stale treatments");
        const auto head = medical.addInjury({InjuryBodyPart::Head, InjuryType::Cut, .1f, .2f, .2f});
        const auto blood = medical.addInjury({InjuryBodyPart::None, InjuryType::BloodLoss, .1f, .2f, .2f});
        require(!applyMedicalItem(medical, inventory, "splints", head) &&
                !applyMedicalItem(medical, inventory, "painkillers", blood), "Respect location and systemic restrictions");
        const auto arm = medical.addInjury({InjuryBodyPart::LeftShoulder, InjuryType::Sprain, .1f, 0, .4f});
        require(applyMedicalItem(medical, inventory, "splints", arm) && inventory.quantity("splints") == 0 &&
                medical.injuries().back().weakness() == .1f && !applyMedicalItem(medical, inventory, "painkillers", arm),
                "A splint should remove three quarters of sprain weakness and zero pain must reject painkillers");
        medical.addInjury({InjuryBodyPart::UpperTorso, InjuryType::Cut, 1.f});
        require(!applyMedicalItem(medical, inventory, "painkillers", 0) && inventory.quantity("painkillers") == 2,
                "Treatment cannot revive a dead player");
        std::cout << "Medical inventory and treatment tests passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
