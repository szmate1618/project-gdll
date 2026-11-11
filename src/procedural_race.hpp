#pragma once

#include "model.hpp"
#include "race_scenario_config.hpp"
#include "vehicle_config.hpp"
#include <string>

namespace viewer {
inline constexpr std::uint32_t proceduralRaceVersion = 1;
struct ProceduralRaceOptions {
    std::uint32_t seed = 42;
    VehicleConfig vehicle;
    std::uint32_t laps = 3;
    std::size_t playerCount = raceMaximumPlayers;
};
struct ProceduralRace {
    Model model;
    RaceScenarioConfig race;
    std::string geometryFingerprint;
};
// A self-contained 1000 x 1000 m landscape and closed, terrain-following road.
// Geometry uses integer 1/1024 m coordinates before conversion to Model, with
// stable integer noise/Bezier sampling. No installed map or cached GLB is read.
ProceduralRace generateProceduralRace(const ProceduralRaceOptions& options);
} // namespace viewer
