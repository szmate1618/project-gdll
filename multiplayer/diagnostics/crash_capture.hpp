#pragma once
#include "report.hpp"
#include <map>

namespace multiplayer::diagnostics {
struct Capture {
    bool started = false;
    std::map<std::string, fs::path> retained;
};
// Call once before initializing graphics or audio. A missing helper is nonfatal.
Capture startCapture(const fs::path& directory, const fs::path& handler, const std::string& launchId,
                     const std::string& build, bool enabled);
} // namespace multiplayer::diagnostics
