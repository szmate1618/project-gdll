#pragma once
#include "model.hpp"

namespace viewer {
// Runtime metres, X across the court, Y up, Z along its 40 m length.
inline constexpr float arenaCourtWidth = 20, arenaCourtLength = 40;
inline constexpr std::uint32_t arenaLevelVersion = 1;
Model buildArenaLevel();
std::string arenaLevelFingerprint(const Model& model);
} // namespace viewer
