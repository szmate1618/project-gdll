#pragma once

#include "procedural_race.hpp"

namespace viewer::procedural_race_detail {
// Authority-only route selection. Horizontal coordinates use 1/1024 m units.
struct ContourRaceTrack {
    std::vector<std::array<std::int32_t,2>> controls;
    std::vector<std::array<std::int32_t,2>> points;
    RaceGate startFinish;
    std::vector<RaceGate> checkpoints;
    std::vector<RaceStart> starts;
};
ContourRaceTrack generateContourRaceTrack(const std::vector<std::int32_t>& heights,
                                         const ProceduralRaceOptions& options);
} // namespace viewer::procedural_race_detail
