#include "vehicle_cornering.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
VehicleCorneringAssist vehicleCorneringAssist(const VehicleConfig& config, float steeringAngle,
    glm::vec3 localVelocity, float yawRate, bool braking, const std::array<WheelTraction, 4>& tires) {
    int supported = 0;
    for (const auto& tire : tires) supported += tire.motion != WheelMotion::Airborne;
    if (supported < 3) return {};
    const float speed = std::abs(localVelocity.z);
    const float roadSpeed = std::clamp((speed - 4) / 6, 0.f, 1.f);
    // Small corrections retain ordinary tire steering. Holding a larger angle
    // progressively adds rotation, with more room for a brake-induced slide.
    const float lock = std::clamp((std::abs(steeringAngle) - .12f) / .22f, 0.f, 1.f);
    const float slipRatio = std::abs(localVelocity.x) / std::max(speed, 1.f);
    const float slipStart = braking ? .5f : .3f;
    const float slipEnd = braking ? 1.5f : 1.f;
    const float recovery = 1 - std::clamp((slipRatio - slipStart) / (slipEnd - slipStart), 0.f, 1.f);
    const float wheelbase = (config.wheels[2].z + config.wheels[3].z - config.wheels[0].z - config.wheels[1].z) * .5f;
    const float cap = braking ? 1.65f : 1.05f;
    const float desired = std::clamp(std::tan(steeringAngle) * -localVelocity.z / wheelbase, -cap, cap);
    const float direction = desired < 0 ? -1.f : 1.f;
    // Add only missing rotation. Never force yaw to a target or snap momentum
    // to the heading; excess slip and steering release remove the assistance.
    const float acceleration = std::clamp(direction * (desired - yawRate) * 6, 0.f, braking ? 5.f : 3.f);
    VehicleCorneringAssist result;
    result.yawAcceleration = direction * acceleration * roadSpeed * lock * recovery;
    // Help the actual course follow the nose, rather than merely rotating the
    // model while it ploughs straight on. Redirect velocity without adding
    // propulsion: this force is perpendicular to horizontal travel.
    const auto travel = glm::vec3(localVelocity.x, 0, localVelocity.z) / std::max(glm::length(glm::vec2(localVelocity.x, localVelocity.z)), .001f);
    const auto side = glm::vec3(1, 0, 0) - travel * travel.x;
    const float sideLength = glm::length(side);
    if (speed > 4 && sideLength > .001f) {
        const float lateral = std::clamp(-localVelocity.x * 2, braking ? -6.f : -2.f, braking ? 6.f : 2.f);
        result.localAcceleration = side * (lateral * roadSpeed * lock / sideLength);
    }
    return result;
}
} // namespace viewer
