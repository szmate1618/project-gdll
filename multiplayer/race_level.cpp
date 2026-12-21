#include "compressed_map.hpp"
#include "race_level.hpp"
#include <algorithm>
#include <stdexcept>

namespace multiplayer {
bool validSessionLevel(const std::string& level) {
    if (level.empty() || level.size() > 240 || level.find_first_of("\\:") != std::string::npos ||
        level.find('\0') != std::string::npos) return false;
    const auto path = std::filesystem::u8path(level);
    if (path.is_absolute() || path.extension() != ".glb") return false;
    for (const auto& part : path) if (part.empty() || part == "." || part == "..") return false;
    return true;
}
std::filesystem::path resolveSessionLevel(const std::filesystem::path& currentMap, const std::string& level) {
    if (!validSessionLevel(level)) throw std::runtime_error("Invalid portable session level path");
    const auto key = std::filesystem::u8path(level);
    const auto normalized = viewer::logicalMapPath(currentMap).lexically_normal();
    auto mapPart = normalized.end();
    auto keyPart = key.end();
    while (mapPart != normalized.begin() && keyPart != key.begin()) {
        --mapPart; --keyPart;
        if (*mapPart != *keyPart) break;
        if (keyPart == key.begin() && std::filesystem::is_regular_file(viewer::storedMapPath(currentMap)))
            return std::filesystem::weakly_canonical(currentMap);
    }
    std::vector<std::filesystem::path> roots{currentMap.parent_path(), currentMap.parent_path().parent_path(), resourceRoot()};
    for (const auto& root : roots) {
        const auto candidate = root / key;
        if (std::filesystem::is_regular_file(viewer::storedMapPath(candidate))) return std::filesystem::weakly_canonical(candidate);
    }
    throw std::runtime_error("Session level is not installed: " + level);
}
void configureRaceSession(Options& options, const viewer::RaceScenarioConfig& race) {
    viewer::validateRaceScenarioConfig(race);
    options.proceduralRace.reset();
    options.proceduralRaceData.reset();
    options.sessionLevel = race.level.generic_string();
    options.map = resolveSessionLevel(options.map, options.sessionLevel);
    options.raceMode = true;
    options.cars = true;
    options.spawn = race.starts.front().position;
}
} // namespace multiplayer
