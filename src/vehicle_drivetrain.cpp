#include "vehicle_drivetrain.hpp"
#include <algorithm>

namespace viewer {
std::array<float, 4> vehicleDriveTorques(const VehicleConfig& config,
                                      const std::array<float, 4>& spinRates,
                                      float targetSpinRate, float totalTorqueLimit, float seconds) {
    std::array<float, 4> result{};
    if (seconds <= 0 || totalTorqueLimit <= 0) return result;
    const int first = config.driveLayout == VehicleDriveLayout::Rear ? 2 : 0;
    const int end = config.driveLayout == VehicleDriveLayout::Front ? 2 : 4;
    const int count = end - first;
    float average = 0;
    for (int i = first; i < end; ++i) average += spinRates[i] / count;
    // A common speed governor replaces four independent wheel-speed servos.
    // The free-wheel spin inertia bounds the correction per fixed step; the
    // 0.8 margin covers the polygonal tires and chassis reaction without chatter.
    const float wheelInertia = .5f * vehicleWheelMassKg * config.tireRadius * config.tireRadius;
    const float limit = totalTorqueLimit / count;
    const float torque = std::clamp(.8f * wheelInertia * (targetSpinRate - average) / seconds, -limit, limit);
    for (int i = first; i < end; ++i) result[i] = torque;
    return result;
}
} // namespace viewer
