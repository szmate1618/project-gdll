#pragma once

#include <algorithm>

namespace viewer {
// Reference broom plus ten 1 kg stones centered 1.30 m from the grip.
inline constexpr float swingStopInertiaKgM2 = 17.4374224f;
// The default player's ordinary braking rate, independent of movement stats.
inline constexpr float swingDecelerationMetresPerSecondSquared = 19.2f;

// Inertia is about the saved grip's swing axis, in kg*m^2. No load keeps the
// ordinary target speed; a load at or beyond the stop threshold permits none.
inline float swingMovementScale(float inertiaKgM2) {
    if (!(inertiaKgM2 > 0)) return 1;
    return std::clamp(1 - inertiaKgM2 / swingStopInertiaKgM2, 0.f, 1.f);
}
} // namespace viewer
