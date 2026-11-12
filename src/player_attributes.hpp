#pragma once

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {

// Normalized player capabilities. Strength values are placeholders and do not
// affect movement, combat or carrying yet; no balance range is assigned to them.
class PlayerAttributes {
public:
    static constexpr float minimumEyesight = .25f;
    static constexpr float maximumEyesight = 2.f;

    float upperBodyStrength() const { return upperBodyStrength_; }
    float lowerBodyStrength() const { return lowerBodyStrength_; }
    float eyesight() const { return eyesight_; }

    void setUpperBodyStrength(float value) { upperBodyStrength_ = finite(value); }
    void setLowerBodyStrength(float value) { lowerBodyStrength_ = finite(value); }
    void setEyesight(float value) {
        eyesight_ = std::clamp(finite(value), minimumEyesight, maximumEyesight);
    }

private:
    static float finite(float value) {
        if (!std::isfinite(value)) throw std::invalid_argument("Player attributes must be finite");
        return value;
    }
    float upperBodyStrength_ = 1.f, lowerBodyStrength_ = 1.f, eyesight_ = 1.f;
};

} // namespace viewer
