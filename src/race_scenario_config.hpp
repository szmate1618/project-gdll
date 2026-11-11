#pragma once

#include <glm/vec2.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace viewer {
// Runtime X east / Z south meters. A forward crossing moves from the negative
// to the positive side of cross(b-a, position-a); height follows the map ground.
struct RaceGate { glm::vec2 a{0}, b{0}; };
struct RaceStart {
    glm::vec2 position{0};
    float yawDegrees = 0; // Player convention: 0 east, -90 north.
};
struct RaceScenarioConfig {
    std::filesystem::path level; // Portable .glb path relative to the content/project root.
    std::string vehicle; // VehicleConfig::id, shared by every competitor.
    std::uint32_t laps = 3;
    RaceGate startFinish;
    std::vector<RaceGate> checkpoints; // Cross in this order before each finish crossing.
    std::vector<RaceStart> starts; // Stable player-slot order; one to eight starts.
};
inline constexpr std::size_t raceMaximumPlayers = 8;
// Also validates direct C++ callers. Throws std::invalid_argument.
void validateRaceScenarioConfig(const RaceScenarioConfig& config);
} // namespace viewer
