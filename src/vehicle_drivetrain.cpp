#include "vehicle_drivetrain.hpp"

namespace viewer {
float vehicleDrivenSpinRate(const VehicleConfig& config, const std::array<float, 4>& spinRates) {
    const int first = config.driveLayout == VehicleDriveLayout::Rear ? 2 : 0;
    const int end = config.driveLayout == VehicleDriveLayout::Front ? 2 : 4;
    const int count = end - first;
    float average = 0;
    for (int i = first; i < end; ++i) average += spinRates[i] / count;
    return average;
}
std::array<float, 4> vehicleDriveTorques(const VehicleConfig& config, float totalTorque) {
    std::array<float, 4> result{};
    const int first = config.driveLayout == VehicleDriveLayout::Rear ? 2 : 0;
    const int end = config.driveLayout == VehicleDriveLayout::Front ? 2 : 4;
    for (int i = first; i < end; ++i) result[i] = totalTorque / (end - first);
    return result;
}
} // namespace viewer
