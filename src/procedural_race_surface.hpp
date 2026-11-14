#pragma once

#include "procedural_race.hpp"

namespace viewer::procedural_race_detail {
inline constexpr int raceRoadShoulderMeters = 2;
// Authority smooths in distance along the closed route, publishing the result.
void smoothRaceRoadProfile(ProceduralRaceData& data);
// Replace only the road/shoulder corridor in the raw landscape. The terrain
// includes the road's collision surface; the asphalt draw has a rendering lift.
void gradeRaceRoadSurface(Model& model, const ProceduralRaceData& data);
}
