#pragma once

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {

// Normalized player attributes; 1 is the baseline for every capability.
class PlayerAttributes {
public:
    static constexpr float minimumMuscleMass = .5f;
    static constexpr float maximumMuscleMass = 2.f;
    static constexpr float minimumEyesight = .25f;
    static constexpr float maximumEyesight = 2.f;

    float upperBodyMuscleMass() const { return upperBodyMuscleMass_; }
    float lowerBodyMuscleMass() const { return lowerBodyMuscleMass_; }
    float eyesight() const { return eyesight_; }

    void setUpperBodyMuscleMass(float value) {
        upperBodyMuscleMass_ = std::clamp(finite(value), minimumMuscleMass, maximumMuscleMass);
    }
    void setLowerBodyMuscleMass(float value) {
        lowerBodyMuscleMass_ = std::clamp(finite(value), minimumMuscleMass, maximumMuscleMass);
    }
    void setEyesight(float value) {
        eyesight_ = std::clamp(finite(value), minimumEyesight, maximumEyesight);
    }

    // Each body region adds .25 at .5 mass, zero at 1, and subtracts .25 at 2.
    float staminaCapacity() const {
        return 1 + staminaBonus(upperBodyMuscleMass_) + staminaBonus(lowerBodyMuscleMass_);
    }
    float jumpHeightMultiplier() const { return 1 + .5f * (lowerBodyMuscleMass_ - 1); }
    float movementSpeedMultiplier() const { return 1 + .25f * (lowerBodyMuscleMass_ - 1); }

private:
    static float staminaBonus(float mass) {
        return (1 - mass) * (mass < 1 ? .5f : .25f);
    }
    static float finite(float value) {
        if (!std::isfinite(value)) throw std::invalid_argument("Player attributes must be finite");
        return value;
    }
    float upperBodyMuscleMass_ = 1.f, lowerBodyMuscleMass_ = 1.f, eyesight_ = 1.f;
};

} // namespace viewer
