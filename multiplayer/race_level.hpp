#pragma once
#include "scene.hpp"

namespace multiplayer {
// Portable content-root key; empty means the launcher's ordinary map.
bool validSessionLevel(const std::string& level);
std::filesystem::path resolveSessionLevel(const std::filesystem::path& currentMap, const std::string& level);
void configureRaceSession(Options& options, const viewer::RaceScenarioConfig& race);
} // namespace multiplayer
