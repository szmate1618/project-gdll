#pragma once
#include "scene.hpp"

namespace multiplayer {
// Slots stay fixed for discovery/replication. Waves consume fresh slots so
// previous corpses persist; a run ends when another full wave cannot fit.
inline constexpr std::size_t arenaZombieCapacity = maxOutdoorZombies;
void configureArenaSession(Options& options);
// Shared by authority and prediction so disallowed actions cannot jitter locally.
void constrainArenaCommand(Command& command, bool canAct);
viewer::PlayerInventory arenaInventory(const std::filesystem::path& root);
viewer::Weapons arenaWeapons(const std::filesystem::path& root, const viewer::PlayerInventory& inventory);
std::string arenaProgressLabel(const ArenaProgress& progress, std::uint32_t personalBest);
} // namespace multiplayer
