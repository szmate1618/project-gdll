#pragma once
#include <cstdint>

namespace viewer::procedural_race_detail {
// Authority-only terrain evaluator inspired by the supplied brief. The original
// JS source was unavailable; warp salts/offsets and ridge construction below
// define this generator's own version, rather than an exact reference port.
double terrainHeight(std::uint32_t seed, double x, double z);
}
