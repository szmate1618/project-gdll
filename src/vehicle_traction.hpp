#pragma once

#include <box3d/id.h>

namespace viewer {
// Shape coefficients: Box3D mixes these geometrically with the ground material.
// On the standard 0.6-friction ground, peak grip is ~0.98 g longitudinal / 0.9 g
// lateral, falling toward ~0.71 g / 0.69 g in a developed skid before load correction.
constexpr float rollingTireFriction = 1.6f;
constexpr float slidingTireFriction = .85f;
constexpr float lateralTireFriction = 1.35f;
constexpr float slidingLateralTireFriction = .8f;

enum class WheelMotion { Airborne, Rolling, Sliding };
struct WheelTraction {
    WheelMotion motion = WheelMotion::Airborne;
    // Signed speeds relative to the supporting body, in meters per second.
    float forwardSpeed = 0;
    float longitudinalSlip = 0, lateralSlip = 0;
    float normalForce = 0; // Support force from the final physics substep, in newtons.
    // Independent axes: a sideways skid does not reduce rolling-direction grip.
    bool longitudinalSliding = false, lateralSliding = false;
    float friction = rollingTireFriction;
    float lateralFriction = lateralTireFriction;
};
// Samples support contacts, including wheel rotation and moving ground.
// Hysteresis keeps rolling/sliding changes stable near the slip threshold.
// Optional reference load enables mild tire load sensitivity. The solver still
// owns load-proportional force limits and the shared longitudinal/lateral budget.
WheelTraction sampleWheelTraction(b3BodyId wheel, const WheelTraction& previous = {},
                                 float seconds = 1.f / 60, float referenceLoad = 0);
// Compatibility for callers without per-axis history.
WheelTraction sampleWheelTraction(b3BodyId wheel, WheelMotion previous);
} // namespace viewer
