#pragma once

#include "player_health.hpp"
#include "player_attributes.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {

struct LandingImpact;

class PlayerVitals {
public:
    static PlayerVitals restore(const PlayerHealth& health, std::uint64_t damageEvents) {
        PlayerVitals result;
        result.health_ = health;
        result.damageEvents_ = damageEvents;
        return result;
    }
    float health() const { return health_.health(); }
    PlayerHealth& healthState() { return health_; }
    const PlayerHealth& healthState() const { return health_; }
    PlayerAttributes& attributes() { return health_.attributes(); }
    const PlayerAttributes& attributes() const { return health_.attributes(); }
    float weariness() const { return weariness_; }
    std::uint64_t damageEvents() const { return damageEvents_; }
    bool bleeding() const { return health_.bleeding(); }
    void advance(double seconds, const DayNightCycle& cycle, bool sleeping) { health_.advance(seconds, cycle, sleeping); }

    bool drown(float fraction) {
        if (!(fraction > 0) || health() <= 0) return false;
        health_.addHypoxia(std::min(fraction, health_.lethalDamageFraction()));
        ++damageEvents_;
        return true;
    }

    void birdContact(std::uint64_t pass, InjuryBodyPart part) {
        // Keep one percent in double precision across successive passes.
        const auto fraction = std::min<double>(health_.lethalDamageFraction(), .01);
        if (fraction <= 0) return;
        birdWound_ = health_.addBirdAbrasion(part, fraction, pass == birdPass_ ? birdWound_ : 0);
        birdPass_ = pass;
        ++damageEvents_;
    }

    // A landing can leave several localized injuries but counts as one damage event.
    bool applyLanding(const LandingImpact& impact);

    // Amount is the actual hit after guarding, in default-health units.
    // Profiles scale scores from actual health lost, including overkill limits.
    float applyDamage(float amount, InjuryBodyPart part, InjuryCause cause = InjuryCause::Unspecified) {
        if (!std::isfinite(amount) || amount <= 0) return 0;
        const float previous = health();
        amount = std::min(previous, amount);
        if (previous - amount == previous) return 0;
        // Division by base health can round a smaller hit up to the lethal
        // fraction. Keep the decision in the same units as the incoming hit.
        const float lethal = health_.lethalDamageFraction();
        const float fraction = amount == previous ? lethal :
            std::min(amount / attributes().baseStats().health, std::nextafter(lethal, 0.f));
        health_.addInjury(PlayerInjury::impact(part, cause, fraction));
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
