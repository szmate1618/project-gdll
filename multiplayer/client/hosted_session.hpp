#pragma once
#include <functional>
#include <string>

namespace multiplayer {
// The caller owns the live server across local player loss. The hosting screen
// returns true for an explicit fresh join or false when the host ends the game.
void runHostingClient(const std::function<void()>& play, const std::function<bool(const std::string&)>& hostingScreen);
}
