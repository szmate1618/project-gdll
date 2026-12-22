#pragma once

#include "player_rig.hpp"

namespace viewer {
// Use an installed local override if available. A missing or unreadable
// override must not disable animation or first-person fists.
std::vector<PlayerSkinVertex> playerModel(const std::filesystem::path& model,
                                        const std::filesystem::path& defaultKey);
} // namespace viewer
