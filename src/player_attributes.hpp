#pragma once

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {

// Attributes and stats are synonyms. Defaults are the starting values; base
// stats include permanent allocation and recalculation, before temporary effects.
// Health/stamina use 1 = the default full pool. Regeneration units are noted below.
struct PlayerStats {
    float upperBodyMuscleMass = 1.f;
    float lowerBodyMuscleMass = 1.f;
    float eyesight = 1.f;
    float health = 1.f;
    float healthRegeneration = .5f; // Fraction of each original injury per game day.
    float stamina = 1.f;
    float staminaRegeneration = 1.f / 120; // Stamina units per simulation second at rest.
    float painTolerance = 0.f;
};

// Short, explosive actions use the jump calibration. For a fixed load the
// work available scales linearly, so launch speed scales with its square root.
// Input is the relevant normalized muscle-mass attribute (0.5 to 2).
inline constexpr float muscleWorkMultiplier(float muscleMass) {
    return 1.f + .5f * (muscleMass - 1.f);
}
inline float muscleSpeedMultiplier(float muscleMass) {
    return std::sqrt(muscleWorkMultiplier(muscleMass));
}

class PlayerAttributes {
public:
    inline static constexpr PlayerStats defaults{};
    static constexpr float minimumMuscleMass = .5f;
    static constexpr float maximumMuscleMass = 2.f;
    static constexpr float minimumEyesight = .25f;
    static constexpr float maximumEyesight = 2.f;

    float upperBodyMuscleMass() const { return values_.upperBodyMuscleMass; }
    float lowerBodyMuscleMass() const { return values_.lowerBodyMuscleMass; }
    float eyesight() const { return values_.eyesight; }

    void setUpperBodyMuscleMass(float value) {
        values_.upperBodyMuscleMass = std::clamp(finite(value), minimumMuscleMass, maximumMuscleMass);
    }
    void setLowerBodyMuscleMass(float value) {
        values_.lowerBodyMuscleMass = std::clamp(finite(value), minimumMuscleMass, maximumMuscleMass);
    }
    void setEyesight(float value) {
        values_.eyesight = std::clamp(finite(value), minimumEyesight, maximumEyesight);
    }
    void setHealth(float value) {
        if (finite(value) <= 0) throw std::invalid_argument("Health attribute must be positive");
        values_.health = value;
    }
    void setHealthRegeneration(float value) { values_.healthRegeneration = nonnegative(value); }
    void setStamina(float value) { values_.stamina = nonnegative(value); }
    void setStaminaRegeneration(float value) { values_.staminaRegeneration = nonnegative(value); }
    void setPainTolerance(float value) {
        if (finite(value) < 0 || value > 1)
            throw std::invalid_argument("Pain tolerance must be between 0 and 1");
        values_.painTolerance = value;
    }

    // Allocated values precede dependent recalculation. Attribute-point spending
    // is not implemented; setters provide the current configuration interface.
    const PlayerStats& allocatedStats() const { return values_; }
    PlayerStats baseStats() const {
        auto base = values_;
        base.stamina = std::max(0.f, values_.stamina + staminaBonus(values_.upperBodyMuscleMass) +
            staminaBonus(values_.lowerBodyMuscleMass));
        return base;
    }
    float jumpHeightMultiplier() const { return muscleWorkMultiplier(values_.lowerBodyMuscleMass); }
    float movementSpeedMultiplier() const { return 1 + .25f * (values_.lowerBodyMuscleMass - 1); }

private:
    static float staminaBonus(float mass) {
        return (1 - mass) * (mass < 1 ? .5f : .25f);
    }
    static float finite(float value) {
        if (!std::isfinite(value)) throw std::invalid_argument("Player attributes must be finite");
        return value;
    }
    static float nonnegative(float value) {
        if (finite(value) < 0) throw std::invalid_argument("Player attribute must be nonnegative");
        return value;
    }
    PlayerStats values_ = defaults;
};

} // namespace viewer
