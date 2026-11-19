#include "hosted_session.hpp"
#include "reconnection.hpp"

namespace multiplayer {
void runHostingClient(const std::function<void()>& play, const std::function<bool(const std::string&)>& hostingScreen) {
    bool rejoining = false;
    for (;;) {
        std::string reason;
        try { play(); return; }
        catch (const ConnectionLost& error) { reason = error.what(); }
        catch (const std::exception& error) {
            if (!rejoining) throw;
            reason = error.what();
        }
        if (!hostingScreen(reason + ". The server is still running.")) return;
        rejoining = true;
    }
}
}
