#pragma once
#include <cstdint>

namespace viewer::procedural_race_detail {
// Authority-only port of createTerrainNoise with its original default options
// and a configurable uint32 seed. Coordinates/elevation are world meters.
// The original JS and reference samples live in tests/reference/terrain-noise/.
double terrainHeight(std::uint32_t seed, double x, double z);
}
