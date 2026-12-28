#pragma once

#include "server/options.hpp"
#include "race_scenario_config.hpp"
#include "campaign.hpp"
#include <array>
#include <vector>

namespace multiplayer {
enum class HostScenarioCategory { Test, Racing, Training, Arena, Campaign };
struct HostScenarioCategoryInfo {
    HostScenarioCategory category;
    const char* name;
    const char* directory;
};
inline constexpr std::array<HostScenarioCategoryInfo, 5> hostScenarioCategories{{
    {HostScenarioCategory::Test, "Test scenarios", "test-scenarios"},
    {HostScenarioCategory::Racing, "Racing", "racing"},
    {HostScenarioCategory::Training, "Training missions", "training-missions"},
    {HostScenarioCategory::Arena, "Arena", "arena"},
    {HostScenarioCategory::Campaign, "Campaign", "campaign"},
}};

struct HostScenario {
    std::filesystem::path path; // Empty selects the ordinary procedural population.
    std::string name, description, error;
    std::size_t count = 0;
    bool traveling = false;
    std::optional<std::size_t> authoredDogs{}; // Empty retains the host's ordinary dog-count control.
    HostScenarioCategory category = HostScenarioCategory::Test;
    std::optional<viewer::RaceScenarioConfig> race{};
    std::filesystem::path map{}; // Already resolved while scanning installed scenarios.
    std::size_t fullTeamCount = 0;
    std::string populationLabel() const;
};

// A session draft. Selecting an authored scenario never changes its file.
class HostSetup {
public:
    explicit HostSetup(const Options& defaults, const std::vector<std::filesystem::path>& scenarioDirectories);
    const std::vector<HostScenario>& scenarios() const { return scenarios_; }
    const std::vector<viewer::VehicleConfig>& raceCars() const { return raceCars_; }
    std::size_t selected = 0;
    std::string port;
    std::string raceSeed = "42", raceGenerator = "default", raceCar, raceLaps = "3";
    bool birds;
    std::size_t dogCount;
    double startHour, dayLengthSeconds;
    mutable std::string campaignRun; // Empty creates a new named run on launch; retained for startup retry.
    std::string campaignName = "New run";
    std::filesystem::path campaignDirectory = campaignSaveDirectory();
    void selectScenario(std::size_t index);
    void restoreOptions();
    // Side-effect free. In particular this must never create a campaign save.
    std::filesystem::path preloadMap() const;
    // Revalidates files; offline play ignores the host port and requests an ephemeral one.
    ServerOptions options(bool singlePlayer = false) const;
private:
    Options defaults_;
    std::vector<HostScenario> scenarios_;
    std::vector<viewer::VehicleConfig> raceCars_;
    std::optional<std::size_t> raceSelection_;
};
} // namespace multiplayer
