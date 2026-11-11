#include "procedural_race_session.hpp"
#include "scene.hpp"
#include <algorithm>
#include <stdexcept>

namespace multiplayer {
void validateProceduralRaceDescriptor(const ProceduralRaceDescriptor& descriptor) {
    if (descriptor.version != viewer::proceduralRaceVersion)
        throw std::invalid_argument("Unsupported procedural race algorithm version");
    if (!descriptor.laps || descriptor.laps > 1000 || !descriptor.players || descriptor.players > viewer::raceMaximumPlayers)
        throw std::invalid_argument("Invalid procedural race laps or starting grid size");
    if (descriptor.vehicle.empty() || descriptor.vehicle.size() > 128 ||
        std::any_of(descriptor.vehicle.begin(), descriptor.vehicle.end(), [](unsigned char c) {
            return !((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_' || c=='-');
        })) throw std::invalid_argument("Invalid procedural race vehicle ID");
}
void configureProceduralRaceSession(Options& options, const ProceduralRaceDescriptor& descriptor) {
    validateProceduralRaceDescriptor(descriptor);
    options.proceduralRace = descriptor;
    options.sessionLevel.clear();
    options.raceMode = options.cars = true;
    options.zombieCount = options.dogCount = 0;
    options.replicaZombieCount.reset();
    options.spawn.reset();
    // A newly generated landscape has no sidecars from the launcher's map.
    options.trees = options.forests = false;
}
viewer::ProceduralRace generateSessionRace(const ProceduralRaceDescriptor& descriptor) {
    validateProceduralRaceDescriptor(descriptor);
    const auto vehicles = viewer::loadVehicleConfigs(resourceRoot() / "vehicles");
    const auto vehicle = std::find_if(vehicles.begin(), vehicles.end(), [&](const auto& config) {
        return config.id == descriptor.vehicle;
    });
    if (vehicle == vehicles.end()) throw std::runtime_error("Procedural race vehicle is not installed: " + descriptor.vehicle);
    auto generated = viewer::generateProceduralRace({descriptor.seed, *vehicle, descriptor.laps, descriptor.players});
    if (generated.geometryFingerprint.size() != 64 ||
        !std::all_of(generated.geometryFingerprint.begin(), generated.geometryFingerprint.end(), [](char c) {
            return (c>='0' && c<='9') || (c>='a' && c<='f');
        })) throw std::runtime_error("Procedural terrain has no valid geometry fingerprint");
    viewer::validateRaceScenarioConfig(generated.race);
    return generated;
}
} // namespace multiplayer
