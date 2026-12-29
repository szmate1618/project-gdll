#include "zombie_scenario_parse.hpp"
#include "race_scenario_parse.hpp"

#include <toml++/toml.hpp>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace viewer {
namespace {

[[noreturn]] void invalid(const std::filesystem::path& path, const std::string& detail) {
    throw std::runtime_error(path.string() + ": " + detail);
}

void checkKeys(const toml::table& table, std::initializer_list<std::string_view> allowed,
               const std::filesystem::path& path, const std::string& prefix = "") {
    for (const auto& [key, value] : table) {
        (void)value;
        if (std::find(allowed.begin(), allowed.end(), key.str()) == allowed.end())
            invalid(path, "unknown scenario setting '" + prefix + std::string(key.str()) + "'");
    }
}

std::int64_t requiredInteger(const toml::node* node,
                             const std::filesystem::path& path, const std::string& key) {
    if (!node || !node->is_integer()) invalid(path, key + " must be an integer");
    return *node->value<std::int64_t>();
}

std::array<float, 2> playerPair(const toml::table& table, const char* key, const std::filesystem::path& path) {
    const auto* values = table[key].as_array();
    if (!values || values->size() != 2)
        invalid(path, std::string("player.") + key + " must contain two finite numbers");
    std::array<float, 2> result;
    for (std::size_t axis = 0; axis < result.size(); ++axis) {
        const auto& node = (*values)[axis];
        const auto value = node.value<double>();
        if ((!node.is_integer() && !node.is_floating_point()) || !value ||
            !std::isfinite(*value) || std::abs(*value) > 1e7)
            invalid(path, std::string("player.") + key + " contains an invalid coordinate");
        result[axis] = static_cast<float>(*value);
    }
    return result;
}

ZombieHordeConfig::Rectangle readRectangle(const toml::node& rectangleNode, const std::filesystem::path& path,
                                          const std::string& setting) {
    const auto* values = rectangleNode.as_array();
    ZombieHordeConfig::Rectangle bounds;
    if (!values || values->size() != bounds.size())
        invalid(path, setting + " must contain four rectangle coordinates");
    for (std::size_t axis = 0; axis < bounds.size(); ++axis) {
        const auto& node = (*values)[axis];
        const auto coordinate = node.value<double>();
        if ((!node.is_integer() && !node.is_floating_point()) || !coordinate ||
            !std::isfinite(*coordinate) || std::abs(*coordinate) > std::numeric_limits<float>::max() / 4.0)
            invalid(path, setting + " must contain four finite coordinates");
        bounds[axis] = *coordinate;
    }
    if (bounds[0] >= bounds[2] || bounds[1] >= bounds[3])
        invalid(path, setting + " requires minimum bounds smaller than maximum bounds");
    return bounds;
}

std::optional<ZombieHordeConfig::Rectangle> rectangle(const toml::table& table, const char* key,
    const std::filesystem::path& path, const std::string& prefix) {
    if (const auto* node = table.get(key)) return readRectangle(*node, path, prefix + key);
    return std::nullopt;
}

void parseRoute(const toml::table& table, ZombieHordeConfig& horde, std::int64_t version,
                const std::filesystem::path& path, const std::string& prefix) {
    if (!table.contains("destinations") && !table.contains("route_mode")) return;
    if (version < zombieRoutesVersion)
        invalid(path, prefix + "destinations and route_mode require version = 9");
    if (horde.movement != ZombieScenarioMovement::travel)
        invalid(path, prefix + "destinations and route_mode require movement = 'travel'");
    if (table.contains("destinations")) {
        const auto* stops = table["destinations"].as_array();
        if (!stops || stops->empty()) invalid(path, prefix + "destinations requires a nonempty array of rectangles");
        for (const auto& stop : *stops)
            horde.destinations.push_back(readRectangle(stop, path,
                prefix + "destinations[" + std::to_string(horde.destinations.size()) + "]"));
    }
    if (const auto* node = table.get("route_mode")) {
        const auto mode = node->value_exact<std::string>();
        if (mode == "patrol") horde.routeMode = ZombieRouteMode::patrol;
        else if (mode == "circular") horde.routeMode = ZombieRouteMode::circular;
        else if (mode != "once") invalid(path, prefix + "route_mode must be 'once', 'patrol' or 'circular'");
    }
}

std::filesystem::path densityPath(const toml::table& table, const char* key,
    const std::filesystem::path& path, const std::string& prefix) {
    const auto* node = table.get(key);
    if (!node) return {};
    const auto value = node->value<std::string>();
    if (!node->is_string() || !value || value->empty() || value->find_first_of("\\:") != std::string::npos ||
        value->find('\0') != std::string::npos || std::filesystem::u8path(*value).is_absolute())
        invalid(path, prefix + key + " must be a nonempty portable relative PNG path");
    return path.parent_path() / std::filesystem::u8path(*value);
}

float placementRadius(const toml::table& table, const std::filesystem::path& path,
                      const std::string& prefix, float defaultRadius) {
    const auto* setting = table.get("placement_search_radius");
    if (!setting) return defaultRadius;
    const auto value = setting->value<double>();
    if ((!setting->is_integer() && !setting->is_floating_point()) || !value ||
        !std::isfinite(*value) || *value < 0 || *value > std::numeric_limits<float>::max() / 4.0)
        invalid(path, prefix + "placement_search_radius must be a finite nonnegative distance in meters");
    return static_cast<float>(*value);
}

} // namespace

std::size_t ZombieGroupScaling::countFor(std::size_t solo, std::size_t survivors) const {
    if (!survivors || cap < solo) throw std::invalid_argument("Invalid team size or zombie cap");
    // Saturate before multiplying, even for an unbounded caller-supplied team size.
    if (extraPerSurvivor && survivors - 1 > (cap - solo) / extraPerSurvivor) return cap;
    return solo + (survivors - 1) * extraPerSurvivor;
}

std::size_t ZombieHordeConfig::countFor(std::size_t survivors) const {
    return scaling ? scaling->countFor(count, survivors) : count;
}

std::size_t ZombieScenarioConfig::count(std::size_t survivors) const {
    if (!survivors) throw std::invalid_argument("Zombie placement requires at least one survivor");
    if (race) validateRaceScenarioConfig(*race);
    if (hordes.empty() && dogPacks.empty() && !race) throw std::invalid_argument("Scenario requires at least one named zombie horde or dog pack");
    (void)dogCount();
    std::size_t total = 0, capacity = 0;
    for (const auto& horde : hordes) {
        if (horde.movement != ZombieScenarioMovement::idle && horde.movement != ZombieScenarioMovement::travel)
            throw std::invalid_argument("Zombie horde '" + horde.name + "' movement must be 'idle' or 'travel'");
        const bool route = !horde.destinations.empty() || horde.routeMode != ZombieRouteMode::once;
        if (route && version < zombieRoutesVersion)
            throw std::invalid_argument("Zombie horde '" + horde.name + "' destinations and route_mode require version = 9");
        if (horde.routeMode != ZombieRouteMode::once && horde.routeMode != ZombieRouteMode::patrol &&
            horde.routeMode != ZombieRouteMode::circular)
            throw std::invalid_argument("Invalid route_mode for zombie horde '" + horde.name + "'");
        if (!horde.destinations.empty() && (horde.destination || !horde.destinationDensity.empty()))
            throw std::invalid_argument("Zombie horde '" + horde.name +
                "' cannot combine destinations with destination or destination_density");
        if (horde.movement == ZombieScenarioMovement::idle && (route || horde.destination || !horde.destinationDensity.empty()))
            throw std::invalid_argument("Zombie horde '" + horde.name +
                "' cannot define destination with movement = 'idle'; use movement = 'travel' for a route");
        if (!std::isfinite(horde.placementSearchRadius) || horde.placementSearchRadius < 0)
            throw std::invalid_argument("Zombie horde '" + horde.name +
                "' placement_search_radius must be finite and nonnegative");
        if (!horde.count || horde.count > zombieScenarioMaximumCount)
            throw std::invalid_argument("Zombie horde '" + horde.name + "' count must be between 1 and 100000");
        if (horde.scaling) {
            if (version < namedZombieGroupsVersion)
                throw std::invalid_argument("Zombie group scaling requires version = 8");
            if (horde.scaling->cap < horde.count || horde.scaling->cap > zombieScenarioMaximumCount ||
                horde.scaling->extraPerSurvivor > zombieScenarioMaximumCount)
                throw std::invalid_argument("Zombie horde '" + horde.name +
                    "' requires count <= cap <= 100000 and extra_per_survivor <= 100000");
        }
        const auto limit = horde.scaling ? horde.scaling->cap : horde.count;
        if (limit > zombieScenarioMaximumCount - capacity)
            throw std::invalid_argument("Zombie scenario total count including caps must not exceed 100000");
        capacity += limit;
        total += horde.countFor(survivors);
    }
    return total;
}

std::size_t ZombieScenarioConfig::dogCount() const {
    std::size_t total = 0;
    for (const auto& pack : dogPacks) {
        if (!pack.count || pack.count > dogScenarioMaximumCount || pack.count > dogScenarioMaximumCount-total)
            throw std::invalid_argument("Dog pack '" + pack.name + "': each count and the scenario dog total must be between 1 and " +
                std::to_string(dogScenarioMaximumCount));
        if (!std::isfinite(pack.placementSearchRadius) || pack.placementSearchRadius < 0)
            throw std::invalid_argument("Dog pack '" + pack.name + "' placement_search_radius must be finite and nonnegative");
        total += pack.count;
    }
    return total;
}

bool ZombieScenarioConfig::needsNavigation() const {
    return std::any_of(hordes.begin(), hordes.end(), [](const ZombieHordeConfig& horde) {
        return horde.movement == ZombieScenarioMovement::travel;
    });
}

std::vector<ZombieHordeConfig> parseZombieHordes(const toml::table& zombies,
    const std::filesystem::path& path, std::int64_t version) {
    std::vector<ZombieHordeConfig> hordes;
    for (const auto& [name, node] : zombies) {
        const auto* table = node.as_table();
        if (!table || name.str().empty())
            invalid(path, "expected named [zombies.HORDE_NAME] tables; migrate old flat zombie settings to version 4");
        const auto prefix = "zombies." + std::string(name.str()) + ".";
        if (table->contains("coordinates"))
            invalid(path, prefix + "coordinates is no longer supported; scenarios use world X/Z meters only (X east, Z south)");
        checkKeys(*table, {"count", "spawn", "destination", "destinations", "route_mode", "movement", "spawn_density",
                          "destination_density", "placement_search_radius", "extra_per_survivor", "cap"}, path, prefix);
        if (version == 4 && (table->contains("spawn_density") || table->contains("destination_density") ||
                             table->contains("placement_search_radius")))
            invalid(path, prefix + "density maps and placement_search_radius require version = 5");
        ZombieHordeConfig horde;
        horde.name = name.str();
        const auto count = requiredInteger(table->get("count"), path, prefix + "count");
        if (count < 1 || static_cast<std::uint64_t>(count) > zombieScenarioMaximumCount)
            invalid(path, prefix + "count must be between 1 and 100000");
        horde.count = static_cast<std::size_t>(count);
        if (table->contains("extra_per_survivor") || table->contains("cap")) {
            if (version < namedZombieGroupsVersion)
                invalid(path, prefix + "extra_per_survivor and cap require version = 8");
            const auto extra = requiredInteger(table->get("extra_per_survivor"), path, prefix + "extra_per_survivor");
            const auto cap = requiredInteger(table->get("cap"), path, prefix + "cap");
            if (extra < 0 || extra > 100000) invalid(path, prefix + "extra_per_survivor must be between 0 and 100000");
            if (cap < count || cap > 100000) invalid(path, prefix + "cap must be between count and 100000");
            horde.scaling = ZombieGroupScaling{static_cast<std::size_t>(extra), static_cast<std::size_t>(cap)};
        }
        if (const auto* movement = table->get("movement")) {
            const auto value = movement->value<std::string>();
            if (!movement->is_string() || !value || (*value != "idle" && *value != "travel"))
                invalid(path, prefix + "movement must be 'idle' or 'travel'");
            horde.movement = *value == "travel" ? ZombieScenarioMovement::travel : ZombieScenarioMovement::idle;
        }
        horde.spawn = rectangle(*table, "spawn", path, prefix);
        horde.destination = rectangle(*table, "destination", path, prefix);
        horde.spawnDensity = densityPath(*table, "spawn_density", path, prefix);
        horde.destinationDensity = densityPath(*table, "destination_density", path, prefix);
        parseRoute(*table, horde, version, path, prefix);
        horde.placementSearchRadius = placementRadius(*table,path,prefix,version == 4 ? 0.f : 100.f);
        hordes.push_back(std::move(horde));
    }
    return hordes;
}

ZombieScenarioConfig loadZombieScenarioConfig(const std::filesystem::path& path) {
    toml::table document;
    try {
        document = toml::parse_file(path.u8string());
    } catch (const toml::parse_error& error) {
        invalid(path, std::string("invalid scenario TOML: ") + error.what());
    }
    checkKeys(document, {"version", "seed", "zombies", "dogs", "player", "level", "race"}, path);
    ZombieScenarioConfig config;
    auto& version = config.version;
    if (document.contains("version")) {
        version = requiredInteger(document.get("version"), path, "version");
        if (version == 3)
            invalid(path, "scenario version 3 requires migration: set version = 4 and add movement = 'travel' "
                "to each zombie group to preserve its existing routes");
        if (version < 4 || version > zombieRoutesVersion)
            invalid(path, "unsupported scenario version; expected version = 4 through 9 with world X/Z meters only");
    }
    if (version < 7 && (document.contains("race") || document.contains("level")))
        invalid(path, "race and level require version = 7");
    const auto* zombies = document["zombies"].as_table();
    const auto* dogs = document["dogs"].as_table();
    if (document.contains("zombies") && (!zombies || zombies->empty()))
        invalid(path, "expected at least one [zombies.HORDE_NAME] table");
    if (document.contains("dogs")) {
        if (version < 6) invalid(path, "dogs require version = 6");
        if (!dogs || dogs->empty()) invalid(path, "expected at least one [dogs.PACK_NAME] table");
    }
    if (document.contains("race")) config.race = parseRaceScenarioConfig(document, path);
    else if (document.contains("level")) invalid(path, "level requires a [race] table");
    if (!zombies && !dogs && !config.race) invalid(path, "expected [zombies.HORDE_NAME] or [dogs.PACK_NAME] tables");
    if (document.contains("player")) {
        const auto* player = document["player"].as_table();
        if (!player) invalid(path, "player must be a [player] table");
        checkKeys(*player, {"spawn", "orientation"}, path, "player.");
        const auto spawn = playerPair(*player, "spawn", path);
        const auto orientation = playerPair(*player, "orientation", path);
        if (std::abs(orientation[0]) > 180 || std::abs(orientation[1]) > 89)
            invalid(path, "player.orientation requires yaw [-180,180] and pitch [-89,89] degrees");
        config.player = ZombieScenarioConfig::Player{spawn, orientation};
    }
    if (document.contains("seed")) {
        const auto seed = requiredInteger(document.get("seed"), path, "seed");
        if (seed < 0 || seed > std::numeric_limits<std::uint32_t>::max())
            invalid(path, "seed must be between 0 and 4294967295");
        config.seed = static_cast<std::uint32_t>(seed);
    }
    if (zombies) config.hordes = parseZombieHordes(*zombies, path, version);
    if (dogs) for (const auto& [name,node] : *dogs) {
        const auto* table = node.as_table();
        if (!table || name.str().empty()) invalid(path,"expected named [dogs.PACK_NAME] tables");
        const auto prefix = "dogs." + std::string(name.str()) + ".";
        checkKeys(*table,{"count","spawn","spawn_density","placement_search_radius"},path,prefix);
        ZombieScenarioConfig::DogPack pack;
        pack.name = name.str();
        const auto count = requiredInteger(table->get("count"),path,prefix+"count");
        if (count < 1 || static_cast<std::uint64_t>(count) > dogScenarioMaximumCount)
            invalid(path,prefix+"count must be between 1 and " + std::to_string(dogScenarioMaximumCount));
        pack.count = static_cast<std::size_t>(count);
        pack.spawn = rectangle(*table,"spawn",path,prefix);
        pack.spawnDensity = densityPath(*table,"spawn_density",path,prefix);
        pack.placementSearchRadius = placementRadius(*table,path,prefix,100.f);
        config.dogPacks.push_back(std::move(pack));
    }
    try { (void)config.count(); }
    catch (const std::invalid_argument& error) { invalid(path, error.what()); }
    return config;
}

} // namespace viewer
