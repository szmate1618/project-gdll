#pragma once
#include "race_scenario_config.hpp"
#include <toml++/toml.hpp>

namespace viewer {
// Private TOML boundary shared with the population scenario loader.
RaceScenarioConfig parseRaceScenarioConfig(const toml::table& document, const std::filesystem::path& path);
}
