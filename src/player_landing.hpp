#pragma once

#include "player_injury.hpp"
#include <array>
#include <cmath>
#include <cstddef>

namespace viewer {
class PlayerVitals;
struct PlayerLanding;

inline constexpr float physicalFallSpeed = 11.5f; // Downward m/s at the walking-to-physics handoff.

// One touchdown, irrespective of how many bodies or physics steps absorbed it.
// The walking controller supplies a single supporting leg with unit weight.
struct LandingImpact {
    float speed = 0; // Downward centre-of-mass speed before the first ground contact, m/s.
    bool rolled = false;
    std::array<float, static_cast<std::size_t>(InjuryBodyPart::None)> impulses{}; // Normal impulse, N s.

    void add(InjuryBodyPart site, float impulse) {
        if (site >= InjuryBodyPart::LeftHand && site < InjuryBodyPart::None &&
            impulse > 0 && std::isfinite(impulse))
            impulses[static_cast<std::size_t>(site)] += impulse;
    }
};

bool receivePlayerLanding(PlayerVitals& vitals, PlayerLanding landing);
} // namespace viewer
