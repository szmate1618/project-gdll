#pragma once

#include "model.hpp"
#include "race_scenario_config.hpp"
#include "vehicle_config.hpp"
#include <array>
#include <string>

namespace viewer {
inline constexpr std::uint32_t proceduralRaceVersion = 6;
inline constexpr int proceduralRaceGridSide = 201;
inline constexpr int proceduralRaceUnitsPerMeter = 1024;
inline constexpr std::size_t proceduralRaceMaximumCoursePoints = 1536;
inline constexpr std::size_t proceduralRaceMinimumCoursePoints = 128;
inline constexpr std::size_t proceduralRaceMaximumCheckpoints = 64;
struct ProceduralRaceOptions {
    std::uint32_t seed = 42;
    VehicleConfig vehicle;
    std::uint32_t laps = 3;
    std::size_t playerCount = raceMaximumPlayers;
};
struct ProceduralRaceSample { std::int32_t x = 0, z = 0, height = 0; };
struct ProceduralRaceData {
    std::vector<std::int32_t> heights; // Unmodified landscape samples; Z-major, +/-500 m, 5 m steps.
    std::vector<ProceduralRaceSample> course; // Smoothed road elevations; closed without repeating the first point.
    std::int32_t roadWidth = 0;
    RaceGate startFinish;
    std::vector<RaceGate> checkpoints;
    std::vector<RaceStart> starts;
};
struct ProceduralRace {
    Model model;
    RaceScenarioConfig race;
    std::string geometryFingerprint;
    ProceduralRaceData data;
};
// Authority samples the analytic terrain once, then publishes these canonical
// 1/1024 m integers. Reconstruction never evaluates analytic noise.
void validateProceduralRaceData(const ProceduralRaceData& data);
ProceduralRaceData generateProceduralRaceData(const ProceduralRaceOptions& options);
ProceduralRace buildProceduralRace(const ProceduralRaceOptions& options, const ProceduralRaceData& data);
// A self-contained kilometer-square landscape and closed graded road.
ProceduralRace generateProceduralRace(const ProceduralRaceOptions& options);
} // namespace viewer
