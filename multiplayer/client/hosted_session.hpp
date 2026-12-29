#pragma once
#include "protocol.hpp"
#include <functional>
#include <string>

namespace multiplayer {
// Owned by one running integrated server's hosting screen. A retry must
// advance past any handshake that was sent before a client error.
struct HostRejoin {
    Welcome identity;
    std::uint32_t attempt = 0;
};

// The caller owns the server across recoverable client errors. The screen
// checks server health, then returns true to rejoin or false to end hosting.
void runHostingClient(const std::function<void()>& play, const std::function<bool(const std::string&)>& hostingScreen);
}
