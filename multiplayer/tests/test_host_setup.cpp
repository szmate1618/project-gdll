#include "client/host_setup.hpp"
#include "session_settings.hpp"
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class F> void rejects(F function, const char* message) {
    try { function(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
void write(const std::filesystem::path& path, const std::string& content) {
    std::ofstream file(path); file << content;
    require(bool(file), "Cannot write host setup fixture");
}
}
int main(int argc, char** argv) {
    try {
        require(argc == 2, "Fixture directory missing");
        const std::filesystem::path directory(argv[1]);
        std::filesystem::create_directories(directory);
        write(directory / "idle.toml", "version = 9\nseed = 42\n[zombies.residents]\ncount = 250\n");
        write(directory / "travel.toml", "version = 9\n[zombies.horde]\ncount = 600\nmovement = 'travel'\n");
        write(directory / "broken.toml", "version = 9\n[zombies.horde]\ncount = -1\n");
        write(directory / "dogs.toml", "version = 9\n[dogs.yards]\ncount=75\nspawn_density='houses.png'\n");
        write(directory / "houses.png", "fixture image exists");
        multiplayer::Options defaults; defaults.map = directory / "map.glb";
        defaults.dogCount = 1000;
        defaults.birds = true; defaults.port = 31234; defaults.dayNight = {7.25, 3600};
        multiplayer::HostSetup setup(defaults, {directory, directory});
        require(setup.scenarios().size() == 8, "Catalog did not deduplicate paths or retain invalid entries");
        for (const auto& scenario : setup.scenarios())
            require((scenario.path.empty() && (scenario.category == multiplayer::HostScenarioCategory::Racing ||
                    scenario.category == multiplayer::HostScenarioCategory::Arena ||
                    scenario.category == multiplayer::HostScenarioCategory::Campaign)) ||
                    scenario.category == multiplayer::HostScenarioCategory::Test,
                    "Existing scenarios and the default session must belong to Test scenarios");
        require(setup.preloadMap() == defaults.map, "Default host draft should warm the configured map");
        for (std::size_t i = 0; i < setup.scenarios().size(); ++i) {
            const auto& scenario = setup.scenarios()[i];
            if (scenario.category == multiplayer::HostScenarioCategory::Arena ||
                scenario.category == multiplayer::HostScenarioCategory::Racing) {
                setup.selectScenario(i);
                require(setup.preloadMap().empty(), "Generated level retained the town preload");
            }
        }
        setup.selectScenario(0);
        auto options = setup.options();
        require(options.scene.dogCount == 1000,"Host defaults lost dog count");
        setup.dogCount = 1500;
        require(setup.options().scene.dogCount == 1500,"Host must support the full dog population limit");
        setup.dogCount = 1501; rejects([&] { setup.options(); },"Oversized dog population accepted");
        setup.dogCount = 10;
        require(setup.options().scene.dogCount == 10,"Host dog selection did not reach authoritative options");
        require(options.scenario.empty() && options.scene.birds && options.scene.port == 31234 &&
                options.scene.dayNight.startHour == 7.25, "Host defaults lost command-line settings");
        for (const auto* port : {"", "0", "65536", "-1", "12x", " 123", "+123"}) {
            setup.port = port; rejects([&] { setup.options(); }, "Invalid port accepted");
            require(setup.options(true).scene.port == 0,
                    "Single player must ignore the hosting port and request an ephemeral port");
        }
        setup.port = "65535";
        for (std::size_t i = 1; i < setup.scenarios().size(); ++i) {
            if (setup.scenarios()[i].path.empty()) continue; // Generated racing is checked below.
            setup.selected = i;
            if (setup.scenarios()[i].path.stem() == "idle") {
                setup.birds = false; setup.startHour = 0; setup.dayLengthSeconds = 0;
                options = setup.options();
                require(options.scenario.filename() == "idle.toml" && !options.scene.birds &&
                        options.scene.dayNight.dayLengthSeconds == 0, "Scenario and session settings did not compose");
                // Recheck the current file when starting, rather than trusting the catalog.
                write(directory / "idle.toml", "invalid = true\n");
                rejects([&] { setup.options(); }, "Changed scenario was not revalidated");
            } else if (setup.scenarios()[i].path.stem() == "dogs") {
                require(setup.scenarios()[i].count == 0 && setup.scenarios()[i].authoredDogs == 75 &&
                        setup.options().scene.dogCount == 75,
                        "Dog-only scenarios must expose and apply authored dog counts instead of the manual host count");
                // Starting must check the density file again, not just catalog it.
                write(directory / "dogs.toml", "version = 9\n[dogs.yards]\ncount=75\nspawn_density='missing.png'\n");
                rejects([&] { setup.options(); },"Missing dog density was not revalidated");
            } else {
                require(!setup.scenarios()[i].error.empty(), "Unavailable scenario has no explanation");
                rejects([&] { setup.options(); }, "Broken or unprepared scenario was accepted");
            }
        }
        setup.restoreOptions();
        require(setup.dogCount == 1000 && setup.birds && setup.startHour == 7.25 && setup.dayLengthSeconds == 3600 && setup.port == "65535",
                "Restore options changed connection settings or lost launch defaults");

        const auto catalog = directory / "catalog";
        std::filesystem::create_directories(catalog / "test-scenarios/check");
        std::filesystem::create_directories(catalog / "racing/time-trial");
        std::filesystem::create_directories(catalog / "training-missions");
        const char* idle = "version = 9\n[zombies.residents]\ncount = 7\n";
        write(catalog / "legacy.toml", idle);
        write(catalog / "test-scenarios/check/scenario.toml", idle);
        write(catalog / "racing/time-trial/scenario.toml",
            "version = 9\nlevel='assets/test.glb'\nseed=91\n"
            "[race]\nvehicle='toyota_corolla_1999'\nlaps=5\n"
            "start_finish=[[110,-65],[130,-65]]\ncheckpoints=[[[110,-50],[130,-50]]]\n"
            "[[race.starts]]\nposition=[120,-70]\nyaw=90\n[zombies.residents]\ncount=7\n");
        write(catalog / "training-missions/basic.toml", std::string(idle) +
            "extra_per_survivor=2\ncap=15\n");
        multiplayer::HostSetup categorized(defaults, {catalog, catalog / "racing", catalog});
        require(categorized.scenarios().size() == 8, "Categorized catalog lost scenarios or duplicated overlapping roots");
        std::array<std::size_t, 5> categoryCounts{};
        for (std::size_t i = 0; i < categorized.scenarios().size(); ++i) {
            const auto& scenario = categorized.scenarios()[i];
            ++categoryCounts[static_cast<std::size_t>(scenario.category)];
            if (scenario.name == "time trial") {
                require(scenario.category == multiplayer::HostScenarioCategory::Racing,
                        "Nested racing scenario was assigned the wrong category");
                categorized.selectScenario(i);
                require(categorized.raceCar == "toyota_corolla_1999" && categorized.raceLaps == "5",
                        "Authored race selection must initialize its vehicle and lap count");
                categorized.raceLaps = "12";
                categorized.raceCar = categorized.raceCars().back().id;
                const auto race = categorized.options();
                require(categorized.preloadMap() == race.scene.map, "Race draft used the wrong menu map");
                require(race.scenario == std::filesystem::weakly_canonical(catalog / "racing/time-trial/scenario.toml"),
                        "Selecting a categorized scenario must preserve its source path");
                require(race.generatedScenario && race.generatedScenario->race && race.generatedScenario->count() == 7 &&
                        race.generatedScenario->race->laps == 12 && race.generatedScenario->race->vehicle == categorized.raceCar &&
                        race.scene.raceMode && race.scene.map.filename() == "test.glb",
                        "Installed race overrides, ambient population, or level selection were lost");
            } else if (scenario.name == "basic") {
                require(scenario.category == multiplayer::HostScenarioCategory::Training,
                        "Direct training scenario was assigned the wrong category");
                require(scenario.error.empty() && scenario.count == 7 && scenario.fullTeamCount == 15 &&
                        scenario.populationLabel().find("15") != std::string::npos,
                        "A scaled scenario should show its solo and full-team population");
            } else if (scenario.category == multiplayer::HostScenarioCategory::Arena) {
                categorized.selectScenario(i);
                const auto arena=categorized.options(true);
                require(arena.scene.arenaMode && !arena.scene.cars && !arena.scene.birds && !arena.scene.dogCount &&
                    arena.scene.dayNight.dayLengthSeconds==0 && arena.scenario.empty(),"Arena did not configure an isolated offline stadium");
            } else if (scenario.category == multiplayer::HostScenarioCategory::Campaign) {
                require(scenario.name == "Máriabesnyő", "Campaign catalog entry is missing");
            } else if (!scenario.path.empty() || scenario.category != multiplayer::HostScenarioCategory::Racing)
                require(scenario.category == multiplayer::HostScenarioCategory::Test,
                           "Legacy or explicitly categorized test scenario was assigned the wrong category");
        }
        require(categoryCounts == std::array<std::size_t, 5>{3, 2, 1, 1, 1}, "Category contents are incorrect");
        categorized.selectScenario(1);
        for (const auto* seed : {"", "-1", "1.2", "4294967296", "word"}) {
            categorized.raceSeed = seed;
            rejects([&] { categorized.options(); }, "Invalid random race seed accepted");
        }
        categorized.raceSeed = "0";
        for (const auto* laps : {"", "0", "1001", "-1", "2.5"}) {
            categorized.raceLaps = laps;
            rejects([&] { categorized.options(); }, "Invalid race lap count accepted");
        }
        categorized.raceLaps = "3"; categorized.raceGenerator = "unsupported";
        rejects([&] { categorized.options(); }, "Unknown race generator accepted");
        categorized.raceGenerator = "default";
        categorized.raceSeed = "4294967295";
        categorized.raceLaps = "8";
        const auto generated = categorized.options(true);
        require(generated.scene.proceduralRace && !generated.generatedScenario && generated.scenario.empty() &&
                generated.scene.proceduralRace->version == viewer::proceduralRaceVersion && generated.scene.proceduralRace->seed == UINT32_MAX &&
                generated.scene.proceduralRace->laps == 8 && generated.scene.proceduralRace->players == 8 &&
                generated.scene.proceduralRace->vehicle == categorized.raceCar && generated.scene.raceMode &&
                generated.scene.cars && generated.scene.port == 0 && generated.scene.zombieCount == 0 &&
                generated.scene.dogCount == 0 && !generated.scene.trees && !generated.scene.forests,
                "Default must prepare a self-contained terrain race without reading the launcher's missing map");
        categorized.restoreOptions();
        require(categorized.raceGenerator == "default" && categorized.raceSeed == "42",
                "Restoring options must select the new Default terrain generator");
        multiplayer::SessionSettings settings;
        settings.zombieCount = 1234; settings.spawn = glm::vec2(12, -34); settings.look = {45, -20};
        settings.startHour = 23.99999999; settings.dayLengthSeconds = 0;
        settings.birds = true; settings.trees = false; settings.vegetation = 4;
        const auto bytes = multiplayer::encode(settings);
        const auto decoded = std::get<multiplayer::SessionSettings>(multiplayer::decode(bytes.data(), bytes.size()));
        require(decoded.zombieCount == 1234 && decoded.spawn == settings.spawn && decoded.startHour == settings.startHour &&
                decoded.birds && !decoded.trees && decoded.vegetation == 4, "Settings round trip lost data or time precision");
        for (std::size_t n = 0; n < bytes.size(); ++n)
            rejects([&] { multiplayer::decode(bytes.data(), n); }, "Truncated settings accepted");
        auto capacity = settings; capacity.zombieCount = 110000;
        require(!multiplayer::encode(capacity).empty(), "Host discovery must accept outdoor actors plus the full interior reserve");
        for (const auto count : {110001u, UINT32_MAX}) {
            auto invalid = settings; invalid.zombieCount = count;
            rejects([&] { multiplayer::encode(invalid); }, "Oversized host population accepted");
        }
        auto invalid = settings; invalid.vegetation = 255;
        rejects([&] { multiplayer::encode(invalid); }, "Invalid vegetation accepted");
        invalid = settings; invalid.startHour = std::numeric_limits<double>::quiet_NaN();
        rejects([&] { multiplayer::encode(invalid); }, "Invalid clock accepted");
        const auto applied = multiplayer::applySessionSettings(defaults, decoded);
        require(applied.map == defaults.map && applied.zombieAssets == defaults.zombieAssets &&
                applied.replicaZombieCount == 1234 && applied.look == settings.look && applied.spawn == settings.spawn,
                "Host settings changed local paths or failed to supply scenario population/spawn/look");
        defaults.explicitLook = true; defaults.look = {-90, 0};
        require(multiplayer::applySessionSettings(defaults, decoded).look == defaults.look,
                "Host settings replaced an explicit local camera orientation");
        std::cout << "Host scenario selection, validation, option defaults and session settings passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
