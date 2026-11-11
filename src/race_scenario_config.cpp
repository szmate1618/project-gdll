#include "race_scenario_parse.hpp"
#include <glm/geometric.hpp>
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace viewer {
namespace {
bool finite(glm::vec2 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::abs(value.x) <= 1e7f && std::abs(value.y) <= 1e7f;
}
void keys(const toml::table& table, std::initializer_list<std::string_view> allowed) {
    for (const auto& [key, node] : table) {
        (void)node;
        if (std::find(allowed.begin(), allowed.end(), key.str()) == allowed.end())
            throw std::invalid_argument("unknown race setting '" + std::string(key.str()) + "'");
    }
}
float number(const toml::node* node, const std::string& name) {
    if (!node || (!node->is_integer() && !node->is_floating_point()))
        throw std::invalid_argument(name + " must be a finite number");
    const auto value = node->value<double>();
    if (!value || !std::isfinite(*value) || std::abs(*value) > 1e7)
        throw std::invalid_argument(name + " must be a finite number within world bounds");
    return static_cast<float>(*value);
}
glm::vec2 point(const toml::node* node, const std::string& name) {
    const auto* array = node ? node->as_array() : nullptr;
    if (!array || array->size() != 2) throw std::invalid_argument(name + " must contain [x,z] in world meters");
    return {number(array->get(0), name), number(array->get(1), name)};
}
RaceGate gate(const toml::node* node, const std::string& name) {
    const auto* array = node ? node->as_array() : nullptr;
    if (!array || array->size() != 2) throw std::invalid_argument(name + " must contain [[x1,z1],[x2,z2]]");
    return {point(array->get(0), name), point(array->get(1), name)};
}
std::string string(const toml::node* node, const char* name) {
    if (!node || !node->is_string()) throw std::invalid_argument(std::string(name) + " must be a string");
    return *node->value<std::string>();
}
}

void validateRaceScenarioConfig(const RaceScenarioConfig& config) {
    const auto level = config.level.generic_string();
    if (level.empty() || level.size() > 240 || config.level.is_absolute() || config.level.extension() != ".glb" ||
        level.find_first_of("\\:") != std::string::npos || level.find('\0') != std::string::npos ||
        std::any_of(config.level.begin(), config.level.end(), [](const auto& part) { return part.empty() || part == "." || part == ".."; }))
        throw std::invalid_argument("level must be a portable relative .glb path of at most 240 bytes without '.' or '..' components");
    if (config.vehicle.empty() || std::any_of(config.vehicle.begin(), config.vehicle.end(), [](unsigned char c) {
        return !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-');
    })) throw std::invalid_argument("race.vehicle must be a vehicle ID");
    if (!config.laps || config.laps > 1000) throw std::invalid_argument("race.laps must be between 1 and 1000");
    const auto validGate = [](const RaceGate& value) {
        const auto edge = value.b - value.a;
        return finite(value.a) && finite(value.b) && glm::dot(edge, edge) > 1e-6f;
    };
    if (!validGate(config.startFinish)) throw std::invalid_argument("race.start_finish must be a finite nondegenerate line");
    if (config.checkpoints.empty() || config.checkpoints.size() > 1024)
        throw std::invalid_argument("race.checkpoints must contain between 1 and 1024 ordered lines");
    for (const auto& checkpoint : config.checkpoints)
        if (!validGate(checkpoint)) throw std::invalid_argument("race.checkpoints must contain finite nondegenerate lines");
    if (config.starts.empty() || config.starts.size() > raceMaximumPlayers)
        throw std::invalid_argument("race.starts must contain between 1 and 8 player positions");
    for (const auto& start : config.starts)
        if (!finite(start.position) || !std::isfinite(start.yawDegrees) || std::abs(start.yawDegrees) > 180)
            throw std::invalid_argument("race.starts requires finite positions and yaw [-180,180] degrees");
}

RaceScenarioConfig parseRaceScenarioConfig(const toml::table& document, const std::filesystem::path& path) {
    try {
        RaceScenarioConfig config;
        config.level = std::filesystem::u8path(string(document.get("level"), "level"));
        const auto* race = document["race"].as_table();
        if (!race) throw std::invalid_argument("race must be a [race] table");
        keys(*race, {"vehicle", "laps", "start_finish", "checkpoints", "starts"});
        config.vehicle = string(race->get("vehicle"), "race.vehicle");
        if (const auto* laps = race->get("laps")) {
            const auto value = laps->is_integer() ? laps->value<std::int64_t>() : std::nullopt;
            if (!value || *value < 1 || *value > 1000) throw std::invalid_argument("race.laps must be an integer between 1 and 1000");
            config.laps = static_cast<std::uint32_t>(*value);
        }
        config.startFinish = gate(race->get("start_finish"), "race.start_finish");
        const auto* checkpoints = race->get_as<toml::array>("checkpoints");
        if (!checkpoints) throw std::invalid_argument("race.checkpoints must be an array of ordered lines");
        for (const auto& checkpoint : *checkpoints) config.checkpoints.push_back(gate(&checkpoint, "race.checkpoints"));
        const auto* starts = race->get_as<toml::array>("starts");
        if (!starts) throw std::invalid_argument("race.starts must contain [[race.starts]] player positions");
        for (const auto& node : *starts) {
            const auto* start = node.as_table();
            if (!start) throw std::invalid_argument("race.starts must contain player tables");
            keys(*start, {"position", "yaw"});
            config.starts.push_back({point(start->get("position"), "race.starts.position"), number(start->get("yaw"), "race.starts.yaw")});
        }
        validateRaceScenarioConfig(config);
        return config;
    } catch (const std::invalid_argument& error) {
        throw std::runtime_error(path.string() + ": " + error.what());
    }
}
} // namespace viewer
