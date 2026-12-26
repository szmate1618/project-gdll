#pragma once
#include "zombie_scenario_config.hpp"
#include <toml++/toml.hpp>

namespace viewer {
// Shared by the standalone and campaign TOML readers.
std::vector<ZombieHordeConfig> parseZombieHordes(const toml::table& zombies,
    const std::filesystem::path& path, std::int64_t version);
}
