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
    require(rejected, "Nonfinite player attribute must be rejected");
}
}

int main() {
    try {
        viewer::PlayerAttributes player;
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
        }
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
            require(std::abs(upper.staminaCapacity() - (1 + test.bonus)) < .00001f &&
                    std::abs(lower.staminaCapacity() - (1 + test.bonus)) < .00001f,
                    "Each muscle mass must independently change stamina linearly on either side of 1");
            require(lower.jumpHeightMultiplier() == test.jump && lower.movementSpeedMultiplier() == test.speed,
                    "Lower muscle mass must linearly change jump height and movement speed");
            require(upper.jumpHeightMultiplier() == 1 && upper.movementSpeedMultiplier() == 1,
                    "Upper muscle mass must preserve jump height and movement speed");
            upper.setLowerBodyMuscleMass(test.mass);
            require(std::abs(upper.staminaCapacity() - (1 + 2 * test.bonus)) < .00001f,
                    "Upper and lower muscle mass stamina effects must add");
        }
        std::cout << "Player attributes defaults, bounds and ownership passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
