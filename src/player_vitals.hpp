#pragma once

#include "player_health.hpp"
#include "player_attributes.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {

class PlayerVitals {
public:
    float health() const { return health_.health(); }
    PlayerHealth& healthState() { return health_; }
    const PlayerHealth& healthState() const { return health_; }
    PlayerAttributes& attributes() { return health_.attributes(); }
    const PlayerAttributes& attributes() const { return health_.attributes(); }
    float weariness() const { return weariness_; }
    std::uint64_t damageEvents() const { return damageEvents_; }
    bool bleeding() const { return health_.bleeding(); }
    void advance(double seconds, const DayNightCycle& cycle, bool sleeping) { health_.advance(seconds, cycle, sleeping); }

    void birdContact(std::uint64_t pass, InjuryBodyPart part) {
        const auto fraction = std::min(health() / attributes().baseStats().health, .01f);
        if (fraction <= 0) return;
        birdWound_ = health_.addAbrasion(part, fraction, pass == birdPass_ ? birdWound_ : 0);
        birdPass_ = pass;
        ++damageEvents_;
    }

    // Amount is the actual hit after guarding, in default-health units.
    // A hit for 10% of this player's base pool starts at 30% pain and 15%
    // weakness. Tolerance affects the response, not the wound itself.
    float applyDamage(float amount, InjuryBodyPart part) {
        if (!std::isfinite(amount) || amount <= 0) return 0;
        const float previous = health();
        amount = std::min(previous, amount);
        if (previous - amount == previous) return 0;
        const float fraction = amount / attributes().baseStats().health;
        health_.addInjury({part, InjuryType::Cut, fraction, std::min(1.f, 3 * fraction),
            std::min(1.f, 1.5f * fraction), {true, false, false}});
        ++damageEvents_;
        return previous - health();
    }

private:
    PlayerHealth health_;
    std::uint64_t birdPass_ = 0, birdWound_ = 0;
    std::uint64_t damageEvents_ = 0; // Direct hits only; healing and blood loss never increment this.
    float weariness_ = 0.f;
};

} // namespace viewer
