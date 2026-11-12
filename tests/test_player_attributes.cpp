#include "player_attributes.hpp"

#include <iostream>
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
        require(player.upperBodyStrength() == 1 && player.lowerBodyStrength() == 1 && player.eyesight() == 1,
                "Player attributes must start at normalized baseline values");
        player.setUpperBodyStrength(1.75f); player.setLowerBodyStrength(.75f);
        player.setEyesight(.5f);
        const auto other = player;
        player.setEyesight(-1);
        require(player.eyesight() == .25f, "Eyesight must clamp to its minimum");
        player.setEyesight(10);
        require(player.eyesight() == 2, "Eyesight must clamp to its maximum");
        require(player.upperBodyStrength() == 1.75f && player.lowerBodyStrength() == .75f,
                "Eyesight changes must preserve strength placeholders");
        require(other.eyesight() == .5f, "Players must own independent attribute values");
        for (const float invalid : {std::numeric_limits<float>::quiet_NaN(),
                                    std::numeric_limits<float>::infinity(),
                                    -std::numeric_limits<float>::infinity()}) {
            rejects([&] { player.setEyesight(invalid); });
            rejects([&] { player.setUpperBodyStrength(invalid); });
            rejects([&] { player.setLowerBodyStrength(invalid); });
        }
        require(player.eyesight() == 2 && player.upperBodyStrength() == 1.75f && player.lowerBodyStrength() == .75f,
                "Rejected inputs must preserve the previous attributes");
        std::cout << "Player attributes defaults, bounds and ownership passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
