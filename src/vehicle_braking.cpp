#include "vehicle_braking.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
float vehicleBrakeTorque(const WheelTraction& traction, float radius) {
    constexpr float holdingTorque = 1400;
    if (traction.motion == WheelMotion::Airborne || std::abs(traction.forwardSpeed) < 3)
        return holdingTorque;
    // A locked tire has slip ratio +1 in either travel direction; excess
    // wheelspin has a negative ratio and still needs braking. Reduce pressure
    // before longitudinal lock consumes the shared longitudinal/lateral grip.
    const float slip = traction.longitudinalSlip / traction.forwardSpeed;
    const float pressure = std::clamp((.2f - slip) / .12f, 0.f, 1.f);
    return std::min(holdingTorque, traction.normalForce * radius * .75f) * pressure;
}
} // namespace viewer
