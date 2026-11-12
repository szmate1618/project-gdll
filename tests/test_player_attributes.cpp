#include "player_attributes.hpp"

#include <iostream>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
template<class F> void rejects(F run) {
    bool rejected = false;
    try { run(); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "Invalid player attribute must be rejected");
}
}

int main() {
    try {
        viewer::PlayerAttributes player;
        const auto defaults = viewer::PlayerAttributes::defaults;
        require(defaults.health == 1 && defaults.healthRegeneration == .5f && defaults.stamina == 1 &&
                defaults.staminaRegeneration == 1.f / 120 && defaults.painTolerance == 0,
                "Default stats must retain the original capacities and regeneration rates");
        require(player.upperBodyMuscleMass() == 1 && player.lowerBodyMuscleMass() == 1 && player.eyesight() == 1,
                "Player attributes must start at normalized baseline values");
        player.setUpperBodyMuscleMass(1.75f); player.setLowerBodyMuscleMass(.75f);
        player.setEyesight(.5f);
        const auto other = player;
        player.setEyesight(-1);
        require(player.eyesight() == .25f, "Eyesight must clamp to its minimum");
        player.setEyesight(10);
        require(player.eyesight() == 2, "Eyesight must clamp to its maximum");
        require(player.upperBodyMuscleMass() == 1.75f && player.lowerBodyMuscleMass() == .75f,
                "Eyesight changes must preserve muscle mass");
        require(other.eyesight() == .5f, "Players must own independent attribute values");
        for (const float invalid : {std::numeric_limits<float>::quiet_NaN(),
                                    std::numeric_limits<float>::infinity(),
                                    -std::numeric_limits<float>::infinity()}) {
            rejects([&] { player.setEyesight(invalid); });
            rejects([&] { player.setUpperBodyMuscleMass(invalid); });
            rejects([&] { player.setLowerBodyMuscleMass(invalid); });
            rejects([&] { player.setHealth(invalid); });
            rejects([&] { player.setHealthRegeneration(invalid); });
            rejects([&] { player.setStamina(invalid); });
            rejects([&] { player.setStaminaRegeneration(invalid); });
            rejects([&] { player.setPainTolerance(invalid); });
        }
        viewer::PlayerAttributes configured;
        configured.setHealth(1.5f); configured.setHealthRegeneration(.75f);
        configured.setStamina(2); configured.setStaminaRegeneration(.02f); configured.setPainTolerance(.4f);
        configured.setUpperBodyMuscleMass(.5f); configured.setLowerBodyMuscleMass(.5f);
        const auto base = configured.baseStats();
        require(base.health == 1.5f && base.healthRegeneration == .75f && base.stamina == 2.5f &&
                base.staminaRegeneration == .02f && base.painTolerance == .4f,
                "Base stats must combine configured values and dependent muscle-mass recalculation");
        require(configured.allocatedStats().stamina == 2 && viewer::PlayerAttributes::defaults.stamina == 1,
                "Recalculation must preserve the allocation and immutable defaults");
        require(configured.baseStats().stamina == base.stamina,
                "Repeated recalculation must not accumulate muscle bonuses");
        rejects([&] { configured.setHealth(0); });
        rejects([&] { configured.setHealth(-1); });
        rejects([&] { configured.setHealthRegeneration(-1); });
        rejects([&] { configured.setStamina(-1); });
        rejects([&] { configured.setStaminaRegeneration(-1); });
        rejects([&] { configured.setPainTolerance(-1); });
        rejects([&] { configured.setPainTolerance(1.01f); });
        require(player.eyesight() == 2 && player.upperBodyMuscleMass() == 1.75f && player.lowerBodyMuscleMass() == .75f,
                "Rejected inputs must preserve the previous attributes");
        player.setUpperBodyMuscleMass(-10); player.setLowerBodyMuscleMass(10);
        require(player.upperBodyMuscleMass() == .5f && player.lowerBodyMuscleMass() == 2,
                "Muscle mass must clamp to its bounds");
        player.setUpperBodyMuscleMass(10); player.setLowerBodyMuscleMass(-10);
        require(player.upperBodyMuscleMass() == 2 && player.lowerBodyMuscleMass() == .5f,
                "Both muscle mass setters must enforce both bounds");
        struct Case { float mass, bonus, jump, speed; };
        for (const Case test : {Case{.5f, .25f, .75f, .875f}, {.75f, .125f, .875f, .9375f},
                               {1, 0, 1, 1}, {1.5f, -.125f, 1.25f, 1.125f}, {2, -.25f, 1.5f, 1.25f}}) {
            viewer::PlayerAttributes upper, lower;
            upper.setUpperBodyMuscleMass(test.mass); lower.setLowerBodyMuscleMass(test.mass);
            require(std::abs(upper.baseStats().stamina - (1 + test.bonus)) < .00001f &&
                    std::abs(lower.baseStats().stamina - (1 + test.bonus)) < .00001f,
                    "Each muscle mass must independently change stamina linearly on either side of 1");
            require(lower.jumpHeightMultiplier() == test.jump && lower.movementSpeedMultiplier() == test.speed,
                    "Lower muscle mass must linearly change jump height and movement speed");
            require(upper.jumpHeightMultiplier() == 1 && upper.movementSpeedMultiplier() == 1,
                    "Upper muscle mass must preserve jump height and movement speed");
            upper.setLowerBodyMuscleMass(test.mass);
            require(std::abs(upper.baseStats().stamina - (1 + 2 * test.bonus)) < .00001f,
                    "Upper and lower muscle mass stamina effects must add");
        }
        std::cout << "Player attributes defaults, bounds and ownership passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
