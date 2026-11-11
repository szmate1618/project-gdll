#pragma once

#include "server/options.hpp"
#include <array>
#include <vector>

namespace multiplayer {
enum class HostScenarioCategory { Test, Racing, Training };
struct HostScenarioCategoryInfo {
    HostScenarioCategory category;
    const char* name;
    const char* directory;
};
inline constexpr std::array<HostScenarioCategoryInfo, 3> hostScenarioCategories{{
    {HostScenarioCategory::Test, "Test scenarios", "test-scenarios"},
    {HostScenarioCategory::Racing, "Racing", "racing"},
    {HostScenarioCategory::Training, "Training missions", "training-missions"},
}};

struct HostScenario {
    std::filesystem::path path; // Empty selects the ordinary procedural population.
    std::string name, description, error;
    std::size_t count = 0;
    bool traveling = false;
    std::optional<std::size_t> authoredDogs{}; // Empty retains the host's ordinary dog-count control.
    HostScenarioCategory category = HostScenarioCategory::Test;
};

// A session draft. Selecting an authored scenario never changes its file.
class HostSetup {
public:
    explicit HostSetup(const Options& defaults, const std::vector<std::filesystem::path>& scenarioDirectories);
    const std::vector<HostScenario>& scenarios() const { return scenarios_; }
    std::size_t selected = 0;
    std::string port;
    bool birds;
    std::size_t dogCount;
    double startHour, dayLengthSeconds;
    void restoreOptions();
    // Revalidates files; offline play ignores the host port and requests an ephemeral one.
    ServerOptions options(bool singlePlayer = false) const;
private:
    Options defaults_;
    std::vector<HostScenario> scenarios_;
};
} // namespace multiplayer
