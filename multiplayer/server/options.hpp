#pragma once

#include "scene.hpp"

namespace multiplayer {

// Scenario loading is authoritative. Clients receive poses, never scenario
// definitions or navigation routes.
struct ServerOptions {
    int reportRetentionDays = 30; // Zero disables the dedicated report receiver.
    std::filesystem::path reportsDirectory;
    Options scene;
    std::filesystem::path scenario, windowSave;
    // Generated races stay in memory; installing or starting one never rewrites a scenario file.
    std::optional<viewer::ZombieScenarioConfig> generatedScenario{};
    // Paths and run IDs stay on the host; only mission text/progress is published.
    std::string campaignRun;
    std::filesystem::path campaignDirectory;
    std::string briefingTitle = "Scenario briefing", briefingDescription = "Prepare your team, then begin the mission.";
};

ServerOptions parseServerOptions(int argc, char** argv);

} // namespace multiplayer
