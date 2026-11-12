#pragma once

#include "player_attributes.hpp"

#include <limits>

namespace viewer {

// Camera draw distances in world metres; saturation is a normalized multiplier.
// Projection magnification changes apparent size, never the player's attributes.
struct EyesightRenderSettings {
    float saturation = 1.f, opaqueDistance = 100.f, invisibleDistance = 200.f;
    float fogScale = 1.f; // Multiplier on the fog's final color contribution.

    float opacity(float distance) const {
        if (!std::isfinite(distance)) return 0.f;
        return std::clamp((invisibleDistance - distance) /
                          (invisibleDistance - opaqueDistance), 0.f, 1.f);
    }
};

// The projection's vertical scale is cot(FOV / 2). At the normal 60-degree
// vertical FOV it is sqrt(3); a scope extends visibility by its optical zoom.
inline float eyesightMagnification(float projectionScale) {
    if (!std::isfinite(projectionScale) || projectionScale <= 0) return 1.f;
    // Leave headroom for rounding when converting back to world distances.
    return std::min(projectionScale / std::sqrt(3.f),
                    std::numeric_limits<float>::max() / 400.f);
}

inline EyesightRenderSettings eyesightRenderSettings(const PlayerAttributes& attributes,
                                                       float projectionScale) {
    const float rangeScale = std::min(attributes.eyesight(), 1.f) * eyesightMagnification(projectionScale);
    const float fogScale = 1.f - .5f * std::clamp(attributes.eyesight() - 1.f, 0.f, 1.f);
    return {attributes.eyesight(), 100.f * rangeScale, 200.f * rangeScale, fogScale};
}

} // namespace viewer
