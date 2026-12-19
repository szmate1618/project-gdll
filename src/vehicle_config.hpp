#pragma once
#include <glm/glm.hpp>
#include <filesystem>
#include <string>
#include <vector>
#include <array>
#include <optional>

namespace viewer {
constexpr std::size_t maxVehicleSeats = 4, maxVehicleTypes = 32, maxVehicleInstances = 1024;
// All vehicle types share this placement pivot, including tilted GIS placements.
constexpr float vehiclePivotHeight = .68f;
constexpr float vehicleWheelMassKg = 25.f;
// Chassis-local meters: X right, Y up, -Z forward. Index 0 is front-left.
struct VehicleSeatConfig {
    glm::vec3 eyePosition, entryPosition, exitPosition;
    float entryRadius = 2;
};
struct VehicleCabinConfig {
    glm::vec3 center, halfExtents; // Chassis-local meters, excluding the lower body.
};
struct VehicleWaterConfig {
    // Effective trapped air when dry. Default is scaled to passenger car mass.
    float airVolumeM3 = 0, frontFraction = .5f;
    float fillSeconds = 52, drainSeconds = 18, damageLeak = 1;
    std::optional<glm::vec3> intake;
};
struct VehicleSuspensionConfig {
    // Body ride frequencies (cycles/s), not the wheel joint's effective-mass frequencies.
    float frontFrequencyHz = 1.6f, rearFrequencyHz = 1.7f;
    float frontDampingRatio = .7f, rearDampingRatio = .7f;
    // Travel from the loaded ride position, in meters.
    float compressionTravel = .14f, droopTravel = .12f;
    float centerOfMassHeight = .52f; // Chassis COM above the neutral tire support plane.
    float frontWeightFraction = .55f; // Fraction of sprung chassis mass on the front axle.
};
enum class VehicleDriveLayout { Front, Rear, All };
struct VehicleTorquePoint { float rpm, torqueNm; };
struct VehicleEngineConfig {
    float idleRpm = 850, redlineRpm = 6500, launchRpm = 1800;
    float engineBrakeNm = 25;
    std::vector<VehicleTorquePoint> torqueCurve{{850, 75}, {1500, 110}, {3000, 145}, {4500, 140}, {6500, 100}};
};
struct VehicleTransmissionConfig {
    std::vector<float> forwardRatios{3.55f, 1.95f, 1.28f, .97f, .79f};
    float reverseRatio = 3.55f, finalDrive = 4.1f;
    float upshiftRpm = 5500, downshiftRpm = 1700, shiftSeconds = .3f;
    float reverseMaxRpm = 2500;
};
struct VehicleConfig {
    std::string id = "prototype", name = "Prototype car";
    float weightKg = 1100; // Total mass including the four wheel assemblies.
    // Full fitted mesh bounds (including mirrors), in meters. Length is the
    // real-car reference; ordinarily width/height retain the authored proportions.
    glm::vec3 dimensions{1.7f, 1.56f, 3.6f}; // width, height, length
    // Optional body width excluding mirrors, for chassis collision and inertia.
    std::optional<float> bodyWidth;
    // Chassis inertia half-height in meters. Contact hulls follow the body profile.
    std::optional<float> chassisHalfHeight;
    // Cab-over trucks need a forward cabin; absent preserves the sedan fit.
    std::optional<VehicleCabinConfig> cabin;
    VehicleWaterConfig water;
    VehicleSuspensionConfig suspension;
    VehicleDriveLayout driveLayout = VehicleDriveLayout::All;
    VehicleEngineConfig engine;
    VehicleTransmissionConfig transmission;
    float dragAreaM2 = .65f, rollingResistance = .012f;
    float serviceBrakeTorqueNm = 1400; // Maximum service/holding torque per suspension point.
    float tireRadius = .36f, tireWidth = .24f;
    float wheelMassKg = vehicleWheelMassKg; // Unsprung mass at each suspension point.
    std::array<glm::vec3, 4> wheels{{{-.83f,-.32f,-1.15f},{.83f,-.32f,-1.15f},
                                  {-.83f,-.32f,1.15f},{.83f,-.32f,1.15f}}};
    std::array<glm::vec3, 2> headlights{{{-.64f,.08f,-1.83f},{.64f,.08f,-1.83f}}};
    std::vector<VehicleSeatConfig> seats{
        {{-.38f,.9f,-.25f},{-1.1f,.8f,-.25f},{-1.65f,.4f,-.25f},2},
        {{ .38f,.9f,-.25f},{ 1.1f,.8f,-.25f},{ 1.65f,.4f,-.25f},2},
        {{-.38f,.9f,1.15f},{-1.1f,.8f,1.15f},{-1.65f,.4f,1.15f},2},
        {{ .38f,.9f,1.15f},{ 1.1f,.8f,1.15f},{ 1.65f,.4f,1.15f},2}};
};
void validateVehicleConfig(const VehicleConfig& config);
VehicleConfig loadVehicleConfig(const std::filesystem::path& path);
std::vector<std::filesystem::path> vehicleConfigFiles(const std::filesystem::path& directory);
std::vector<VehicleConfig> loadVehicleConfigs(const std::filesystem::path& directory);
const char* vehicleSeatName(std::size_t seat);
} // namespace viewer
