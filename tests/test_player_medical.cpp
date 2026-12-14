#include "player_medical.hpp"
#include "player_vitals.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/inventory_drag.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}
int main() {
    try {
        using namespace viewer;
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
        require(applyMedicalItem(medical, inventory, "painkillers", hand) &&
                medical.injuries().back().pain() == .15f && medical.injuries().back().weakness() == .15f &&
                !applyMedicalItem(medical, inventory, "painkillers", hand) && inventory.quantity("painkillers") == 2,
                "Pain relief must halve pain exactly once without changing weakness");
        require(applyMedicalItem(medical, inventory, "splints", hand) && medical.injuries().back().weakness() == .075f &&
                medical.injuries().back().pain() == .15f && player.bleeding() &&
                !applyMedicalItem(medical, inventory, "splints", hand) && inventory.quantity("splints") == 1,
                "A splint must halve only limb weakness and leave bleeding alone");
        require(applyMedicalItem(medical, inventory, "advanced_bandages", hand) && player.health() == untreated &&
                !player.bleeding() && !applyMedicalItem(medical, inventory, "advanced_bandages", first) &&
                !applyMedicalItem(medical, inventory, "advanced_bandages", hand) && inventory.quantity("advanced_bandages") == 1,
                "Advanced dressings stop bleeding without instantly healing or stacking with other dressings");
        medical.advance(800, {}, false);
        require(std::abs(medical.injuries().back().pain() - .075f) < 1e-6f &&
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
        require(!applyMedicalItem(medical, inventory, "painkillers", head) && inventory.quantity("painkillers") == 2,
                "Treatment cannot revive a dead player");
        std::cout << "Medical inventory and treatment tests passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
