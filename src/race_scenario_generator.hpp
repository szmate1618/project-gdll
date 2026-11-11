#pragma once

#include "race_scenario_config.hpp"
#include "vehicle_config.hpp"

namespace viewer {
struct Model;
class CollisionWorld;
struct RaceGenerationOptions {
    std::filesystem::path level;
    std::uint32_t seed = 42;
    VehicleConfig vehicle;
    std::uint32_t laps = 3;
    std::size_t playerCount = raceMaximumPlayers;
};
// The default random algorithm uses transformed roads in the loaded map and
// checks the rendered ground and static clearance. Same input and seed produce
// the same course. Throws std::runtime_error when no suitable cycle exists.
RaceScenarioConfig generateRaceScenario(const Model& model, const CollisionWorld& collision,
                                        const RaceGenerationOptions& options);
} // namespace viewer
