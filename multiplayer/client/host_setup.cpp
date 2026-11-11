#include "host_setup.hpp"
#include "zombie_scenario_config.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <stdexcept>

namespace multiplayer {
namespace {
viewer::ZombieScenarioConfig validateScenario(const std::filesystem::path& path, const std::filesystem::path& map) {
    auto scenario = viewer::loadZombieScenarioConfig(path);
    if (scenario.count() > maxOutdoorZombies) throw std::runtime_error("Scenario exceeds the multiplayer population limit.");
    if (scenario.needsNavigation()) {
        auto navigation = map; navigation.replace_extension(".navmesh");
        if (!std::filesystem::is_regular_file(navigation))
            throw std::runtime_error("This scenario needs prepared navigation for the selected map.");
    }
    for (const auto& group : scenario.hordes)
        for (const auto& density : {group.spawnDensity, group.destinationDensity})
            if (!density.empty() && !std::filesystem::is_regular_file(density))
                throw std::runtime_error("A scenario placement image is missing: " + density.filename().string());
    for (const auto& pack : scenario.dogPacks)
        if (!pack.spawnDensity.empty() && !std::filesystem::is_regular_file(pack.spawnDensity))
            throw std::runtime_error("A dog placement image is missing: " + pack.spawnDensity.filename().string());
    return scenario;
}
}
HostSetup::HostSetup(const Options& defaults, const std::vector<std::filesystem::path>& directories) :
    port(std::to_string(defaults.port)), birds(defaults.birds), dogCount(defaults.dogCount), startHour(defaults.dayNight.startHour),
    dayLengthSeconds(defaults.dayNight.dayLengthSeconds), defaults_(defaults) {
    scenarios_.push_back({{}, "Default session", "Normal population near the starting area.", {}, defaults.zombieCount, false});
    std::map<std::filesystem::path, HostScenarioCategory> paths;
    const auto scan = [&](const std::filesystem::path& directory, HostScenarioCategory category) {
        if (!std::filesystem::is_directory(directory)) return;
        for (const auto& entry : std::filesystem::directory_iterator(directory)) {
            // Category directories are scanned separately with their own category.
            if (entry.is_directory() && std::any_of(hostScenarioCategories.begin(), hostScenarioCategories.end(),
                [&](const auto& info) { return entry.path().filename() == info.directory; })) continue;
            const auto file = entry.is_directory() ? entry.path() / "scenario.toml" : entry.path();
            if (file.extension() != ".toml" || !std::filesystem::is_regular_file(file)) continue;
            const auto [position, inserted] = paths.emplace(std::filesystem::weakly_canonical(file), category);
            // An explicit category also wins when the same file is found through a legacy root.
            if (!inserted && position->second == HostScenarioCategory::Test) position->second = category;
        }
    };
    for (const auto& directory : directories) {
        const auto info = std::find_if(hostScenarioCategories.begin(), hostScenarioCategories.end(),
            [&](const auto& category) { return directory.filename() == category.directory; });
        scan(directory, info == hostScenarioCategories.end() ? HostScenarioCategory::Test : info->category);
        for (const auto& category : hostScenarioCategories) scan(directory / category.directory, category.category);
    }
    for (const auto& [file, category] : paths) {
        HostScenario item;
        item.path = file;
        item.category = category;
        item.name = (file.filename() == "scenario.toml" ? file.parent_path().filename() : file.stem()).string();
        std::replace(item.name.begin(), item.name.end(), '-', ' ');
        try {
            const auto config = viewer::loadZombieScenarioConfig(file);
            item.count = config.count(); item.traveling = config.needsNavigation();
            if (!config.dogPacks.empty()) item.authoredDogs = config.dogCount();
            item.description = std::to_string(config.hordes.size()) + " zombie groups. " +
                (item.traveling ? "Includes scripted travel." : "No initial scripted travel.");
            if (item.authoredDogs) item.description += " " + std::to_string(*item.authoredDogs) + " dogs placed by the scenario.";
            validateScenario(file, defaults.map);
        } catch (const std::exception& error) { item.error = error.what(); }
        scenarios_.push_back(std::move(item));
    }
}
void HostSetup::restoreOptions() {
    dogCount = defaults_.dogCount;
    birds = defaults_.birds; startHour = defaults_.dayNight.startHour; dayLengthSeconds = defaults_.dayNight.dayLengthSeconds;
}
ServerOptions HostSetup::options(bool singlePlayer) const {
    if (selected >= scenarios_.size()) throw std::runtime_error("Choose a scenario.");
    unsigned value = 0;
    if (!singlePlayer) {
        const auto parsed = std::from_chars(port.data(), port.data() + port.size(), value);
        if (parsed.ec != std::errc{} || parsed.ptr != port.data() + port.size() || value < 1 || value > 65535)
            throw std::runtime_error("UDP port must be between 1 and 65535.");
    }
    if (!std::isfinite(startHour) || startHour < 0 || startHour >= 24 || !std::isfinite(dayLengthSeconds) ||
        dayLengthSeconds < 0 || (dayLengthSeconds > 0 && dayLengthSeconds < 1) || dayLengthSeconds > 86400)
        throw std::runtime_error("Choose a valid starting time and day/night cycle.");
    if (dogCount > viewer::maxDogs) throw std::runtime_error("Choose between 0 and " + std::to_string(viewer::maxDogs) + " dogs.");
    ServerOptions result; result.scene = defaults_; result.scenario = scenarios_[selected].path;
    result.scene.port = static_cast<std::uint16_t>(value); result.scene.birds = birds;
    result.scene.dogCount = dogCount;
    result.scene.dayNight = {startHour, dayLengthSeconds};
    if (!result.scenario.empty()) {
        const auto scenario = validateScenario(result.scenario, result.scene.map);
        if (!scenario.dogPacks.empty()) result.scene.dogCount = scenario.dogCount();
    }
    return result;
}
} // namespace multiplayer
