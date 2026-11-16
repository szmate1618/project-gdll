#include "session_settings.hpp"
#include "race_level.hpp"
#include "arena.hpp"

namespace multiplayer {
SessionSettings sessionSettings(const Options& options, const Scene& scene) {
    SessionSettings settings;
    settings.sessionLevel = options.sessionLevel;
    settings.raceMode = options.raceMode;
    settings.arenaMode = options.arenaMode;
    settings.campaignMode = options.campaignMode;
    if (scene.race) for (const auto& gate : scene.race->checkpoints)
        settings.raceCheckpoints.push_back((gate.a + gate.b) * .5f);
    settings.proceduralRace = options.proceduralRace;
    settings.proceduralRaceData = scene.proceduralRaceData;
    settings.zombieCount = static_cast<std::uint32_t>(scene.zombies.instances.size());
    settings.dogCount = static_cast<std::uint32_t>(scene.dogs.instances.size());
    settings.zombieRadius = options.zombieRadius;
    settings.startHour = options.dayNight.startHour;
    settings.dayLengthSeconds = options.dayNight.dayLengthSeconds;
    settings.spawn = options.spawn; settings.look = scene.spawnOrientation;
    if (options.proceduralRace) settings.spawn = glm::vec2(scene.spawnEye.x, scene.spawnEye.z);
    settings.trees = options.trees; settings.forests = options.forests;
    settings.cars = options.cars; settings.birds = options.birds;
    settings.vegetation = static_cast<std::uint8_t>(options.vegetation.source);
    settings.explicitVegetation = options.vegetation.explicitSelection;
    return settings;
}
Options applySessionSettings(const Options& local, const SessionSettings& settings) {
    if (settings.campaignMode && (settings.raceMode || settings.arenaMode || settings.proceduralRace ||
        settings.sessionLevel!="mariabesnyo/mariabesnyo.glb" || !settings.cars || settings.birds || settings.dogCount))
        throw std::runtime_error("Conflicting campaign settings");
    if (settings.arenaMode && (settings.raceMode || settings.proceduralRace || !settings.sessionLevel.empty() ||
        settings.cars || settings.birds || settings.trees || settings.forests || settings.dogCount ||
        settings.zombieCount != arenaZombieCapacity)) throw std::runtime_error("Conflicting arena session settings");
    if (settings.proceduralRace) {
        validateProceduralRaceDescriptor(*settings.proceduralRace);
        if (!settings.raceMode || !settings.sessionLevel.empty())
            throw std::runtime_error("Conflicting procedural session level");
        if (!settings.proceduralRaceData) throw std::runtime_error("Host did not provide procedural race terrain");
        viewer::validateProceduralRaceData(*settings.proceduralRaceData);
        if (settings.proceduralRaceData->starts.size()!=settings.proceduralRace->players)
            throw std::runtime_error("Host race grid does not match its advertised player count");
    } else if (settings.proceduralRaceData) throw std::runtime_error("Procedural terrain has no race descriptor");
    auto result = local;
    result.sessionLevel = settings.sessionLevel;
    result.raceMode = settings.raceMode;
    result.arenaMode = settings.arenaMode;
    result.campaignMode = settings.campaignMode;
    result.raceCheckpoints = settings.raceCheckpoints;
    result.proceduralRace = settings.proceduralRace;
    result.proceduralRaceData = settings.proceduralRaceData;
    if (!settings.sessionLevel.empty()) result.map = resolveSessionLevel(local.map, settings.sessionLevel);
    result.zombieCount = settings.zombieCount; result.replicaZombieCount = settings.zombieCount;
    result.dogCount = settings.dogCount;
    result.zombieRadius = settings.zombieRadius;
    result.spawn = settings.spawn;
    if (!local.explicitLook) result.look = settings.look;
    result.dayNight = {settings.startHour, settings.dayLengthSeconds};
    result.trees = settings.trees; result.forests = settings.forests;
    result.cars = settings.cars; result.birds = settings.birds;
    result.vegetation.source = static_cast<viewer::VegetationSource>(settings.vegetation);
    result.vegetation.explicitSelection = settings.explicitVegetation;
    return result;
}
} // namespace multiplayer
