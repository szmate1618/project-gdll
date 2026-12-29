#include "hosted_session.hpp"
#include <new>

namespace multiplayer {
void runHostingClient(const std::function<void()>& play, const std::function<bool(const std::string&)>& hostingScreen) {
    for (;;) {
        try { play(); return; }
        catch (const std::bad_alloc&) { throw; }
        catch (const std::exception& error) {
            // The screen checks the server before drawing and while waiting.
            // Server failures and errors in the screen itself must propagate.
            if (!hostingScreen(std::string(error.what()) + ". The server is still running.")) return;
        }
    }
}
}
