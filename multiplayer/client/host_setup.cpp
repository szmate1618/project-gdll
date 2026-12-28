#include "compressed_map.hpp"
#include "host_setup.hpp"
#include "arena.hpp"
#include "asset_validation.hpp"
#include "race_level.hpp"
#include "race_scenario_generator.hpp"
#include "procedural_race_session.hpp"
#include "procedural_race.hpp"
#include "zombie_scenario_config.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <limits>
#include <stdexcept>

namespace multiplayer {
namespace {
std::uint32_t raceNumber(const std::string& text, const char* name, std::uint32_t minimum, std::uint32_t maximum) {
    std::uint32_t value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || value < minimum || value > maximum)
        throw std::runtime_error(std::string("Race ") + name + " must be an integer from " + std::to_string(minimum) + " to " + std::to_string(maximum) + '.');
    return value;
}
std::filesystem::path generatedLevel(const std::filesystem::path& map) {
    auto key = std::filesystem::absolute(viewer::logicalMapPath(map)).lexically_normal().lexically_relative(
        std::filesystem::absolute(resourceRoot()).lexically_normal());
    if (key.empty() || *key.begin() == "..") key = viewer::logicalMapPath(map).filename();
    return key;
}
viewer::ZombieScenarioConfig validateScenario(const std::filesystem::path& path, const std::filesystem::path& map) {
    auto scenario = viewer::loadZombieScenarioConfig(path);
    if (scenario.count(maxPlayers) > maxOutdoorZombies) throw std::runtime_error("Scenario exceeds the multiplayer population limit.");
    if (scenario.needsNavigation()) {
        auto navigation = viewer::logicalMapPath(map); navigation.replace_extension(".navmesh");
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
std::string HostScenario::populationLabel() const {
    if (fullTeamCount > count)
        return std::to_string(count) + " to " + std::to_string(fullTeamCount) + " zombies";
    return std::to_string(count) + (count == 1 ? " zombie" : " zombies");
}

HostSetup::HostSetup(const Options& defaults, const std::vector<std::filesystem::path>& directories) :
    port(std::to_string(defaults.port)), birds(defaults.birds), dogCount(defaults.dogCount), startHour(defaults.dayNight.startHour),
    dayLengthSeconds(defaults.dayNight.dayLengthSeconds), defaults_(defaults) {
    raceCars_ = viewer::loadVehicleConfigs(resourceRoot() / "vehicles");
    raceCar = raceCars_.front().id;
    scenarios_.push_back({{}, "Default session", "Normal population near the starting area.", {}, defaults.zombieCount, false});
    HostScenario random;
    random.category = HostScenarioCategory::Racing;
    random.name = "Random race";
    random.description = "Generate a repeatable circuit from a numeric seed.";
    scenarios_.push_back(std::move(random));
    HostScenario arena;
    arena.category=HostScenarioCategory::Arena;
    arena.name="Futsal arena";
    arena.description="Survive growing zombie waves in an enclosed stadium. Reference axe only.";
    arena.authoredDogs=0;
    scenarios_.push_back(std::move(arena));
    if (defaults.arenaMode) selected=scenarios_.size()-1;
    HostScenario campaign;
    campaign.category=HostScenarioCategory::Campaign; campaign.name="Máriabesnyő";
    campaign.description="Three cooperative missions. Switch between independent named runs; progress is saved on this host.";
    campaign.authoredDogs=0;
    try { auto options=defaults; configureCampaign(options); campaign.name=campaignConfig().title; campaign.map=options.map; }
    catch (const std::exception& error) { campaign.error=error.what(); }
    scenarios_.push_back(std::move(campaign));
    std::map<std::filesystem::path, HostScenarioCategory> paths;
    const auto scan = [&](const std::filesystem::path& directory, HostScenarioCategory category) {
        if (category==HostScenarioCategory::Arena || category==HostScenarioCategory::Campaign) return;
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
            item.fullTeamCount = config.count(maxPlayers);
            item.race = config.race;
            if (!config.dogPacks.empty()) item.authoredDogs = config.dogCount();
            auto level = defaults.map;
            if (category == HostScenarioCategory::Racing) {
                if (!config.race) throw std::runtime_error("A racing scenario requires a level and a [race] definition.");
                level = resolveSessionLevel(defaults.map, config.race->level.generic_string());
                item.description = std::to_string(config.race->checkpoints.size()) + " checkpoints / " +
                    std::to_string(config.race->starts.size()) + " starting positions.";
            } else {
                if (config.race) throw std::runtime_error("Install racing scenarios in the scenarios/racing folder.");
                item.description = std::to_string(config.hordes.size()) +
                    (config.hordes.size() == 1 ? " zombie group. " : " zombie groups. ");
                if (item.fullTeamCount > item.count) item.description += "Scales with team size. ";
                item.description += item.traveling ? "Includes scripted travel." : "No initial scripted travel.";
            }
            if (item.authoredDogs) item.description += " " + std::to_string(*item.authoredDogs) + " dogs placed by the scenario.";
            validateScenario(file, level);
            item.map = level;
        } catch (const std::exception& error) { item.error = error.what(); }
        scenarios_.push_back(std::move(item));
    }
}
std::filesystem::path HostSetup::preloadMap() const {
    if (selected >= scenarios_.size()) return {};
    const auto& scenario = scenarios_[selected];
    if (!scenario.error.empty() || scenario.category == HostScenarioCategory::Arena) return {};
    if (scenario.category == HostScenarioCategory::Racing && !scenario.race && raceGenerator != "in-town")
        return {};
    return scenario.map.empty() ? defaults_.map : scenario.map;
}
void HostSetup::selectScenario(std::size_t index) {
    const auto& scenario = scenarios_.at(index);
    if (selected == index) return;
    selected = index;
    if (scenario.category == HostScenarioCategory::Racing && raceSelection_ != index) {
        raceSelection_ = index;
        if (scenario.race) {
            raceCar = scenario.race->vehicle;
            raceLaps = std::to_string(scenario.race->laps);
        }
    }
}
void HostSetup::restoreOptions() {
    dogCount = defaults_.dogCount;
    birds = defaults_.birds; startHour = defaults_.dayNight.startHour; dayLengthSeconds = defaults_.dayNight.dayLengthSeconds;
    raceSeed = "42"; raceGenerator = "default";
    const auto& scenario = scenarios_.at(selected);
    raceCar = scenario.race ? scenario.race->vehicle : raceCars_.front().id;
    raceLaps = scenario.race ? std::to_string(scenario.race->laps) : "3";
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
    result.scene.proceduralRace.reset();
    result.scene.proceduralRaceData.reset();
    result.scene.arenaMode=false;
    result.scene.campaignMode=false;
    result.briefingTitle=scenarios_[selected].name;
    result.briefingDescription=scenarios_[selected].description;
    result.scene.port = static_cast<std::uint16_t>(value); result.scene.birds = birds;
    result.scene.dogCount = dogCount;
    result.scene.dayNight = {startHour, dayLengthSeconds};
    if (scenarios_[selected].category==HostScenarioCategory::Campaign) {
        configureCampaign(result.scene);
        CampaignSaves saves(campaignDirectory);
        const auto run=campaignRun.empty()?saves.create(campaignName):saves.read(campaignRun);
        if (run.completed==campaignMissionCount) throw std::runtime_error("This campaign run is complete. Create a new run to play again.");
        if (run.archived) throw std::runtime_error("Restore this archived run before continuing it.");
        campaignRun=run.id;
        saves.played(run.id,singlePlayer);
        result.campaignRun=run.id; result.campaignDirectory=campaignDirectory;
        return result;
    }
    if (scenarios_[selected].category==HostScenarioCategory::Arena) {
        configureArenaSession(result.scene);
        return result;
    }
    if (scenarios_[selected].category == HostScenarioCategory::Racing) {
        const auto laps = raceNumber(raceLaps, "lap count", 1, 1000);
        const auto car = std::find_if(raceCars_.begin(), raceCars_.end(), [&](const auto& candidate) { return candidate.id == raceCar; });
        if (car == raceCars_.end()) throw std::runtime_error("Choose an installed race car.");
        viewer::ZombieScenarioConfig config;
        if (result.scenario.empty()) {
            const auto seed = raceNumber(raceSeed, "seed", 0, std::numeric_limits<std::uint32_t>::max());
            if (raceGenerator == "default") {
                ProceduralRaceDescriptor descriptor;
                descriptor.version = viewer::proceduralRaceVersion;
                descriptor.seed = seed;
                descriptor.vehicle = car->id;
                descriptor.laps = laps;
                descriptor.players = static_cast<std::uint32_t>(viewer::raceMaximumPlayers);
                configureProceduralRaceSession(result.scene, descriptor);
                return result;
            }
            if (raceGenerator != "in-town") throw std::runtime_error("Choose a supported race generator.");
            const auto model = loadSessionMap(defaults_.map);
            const viewer::CollisionWorld collision(model);
            config.seed = seed;
            config.race = viewer::generateRaceScenario(model, collision,
                {generatedLevel(defaults_.map), seed, *car, laps, viewer::raceMaximumPlayers});
        } else {
            config = viewer::loadZombieScenarioConfig(result.scenario);
            if (!config.race) throw std::runtime_error("This file has no race definition.");
            config.race->vehicle = car->id;
            config.race->laps = laps;
        }
        viewer::validateRaceScenarioConfig(*config.race);
        configureRaceSession(result.scene, *config.race);
        if (!result.scenario.empty()) validateScenario(result.scenario, result.scene.map);
        result.generatedScenario = std::move(config);
        return result;
    }
    if (!result.scenario.empty()) {
        const auto scenario = validateScenario(result.scenario, result.scene.map);
        if (scenario.race) throw std::runtime_error("Choose racing scenarios from the Racing category.");
        if (!scenario.dogPacks.empty()) result.scene.dogCount = scenario.dogCount();
    }
    return result;
}
} // namespace multiplayer
