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
    options.proceduralRaceData.reset();
    options.sessionLevel.clear();
    options.raceMode = options.cars = true;
    options.zombieCount = options.dogCount = 0;
    options.replicaZombieCount.reset();
    options.spawn.reset();
    // A newly generated landscape has no sidecars from the launcher's map.
    options.trees = options.forests = false;
}
namespace {
viewer::ProceduralRaceOptions raceOptions(const ProceduralRaceDescriptor& descriptor) {
    validateProceduralRaceDescriptor(descriptor);
    const auto vehicles = viewer::loadVehicleConfigs(resourceRoot() / "vehicles");
    const auto vehicle = std::find_if(vehicles.begin(), vehicles.end(), [&](const auto& config) {
        return config.id == descriptor.vehicle;
    });
    if (vehicle == vehicles.end()) throw std::runtime_error("Procedural race vehicle is not installed: " + descriptor.vehicle);
    return {descriptor.seed, *vehicle, descriptor.laps, descriptor.players};
}
viewer::ProceduralRace checkedRace(viewer::ProceduralRace generated) {
    if (generated.geometryFingerprint.size() != 64 ||
        !std::all_of(generated.geometryFingerprint.begin(), generated.geometryFingerprint.end(), [](char c) {
            return (c>='0' && c<='9') || (c>='a' && c<='f');
        })) throw std::runtime_error("Procedural terrain has no valid geometry fingerprint");
    viewer::validateRaceScenarioConfig(generated.race);
    return generated;
}
} // namespace
viewer::ProceduralRace generateSessionRace(const ProceduralRaceDescriptor& descriptor) {
    return checkedRace(viewer::generateProceduralRace(raceOptions(descriptor)));
}
viewer::ProceduralRace buildSessionRace(const ProceduralRaceDescriptor& descriptor,
                                       const viewer::ProceduralRaceData& data) {
    return checkedRace(viewer::buildProceduralRace(raceOptions(descriptor), data));
}
} // namespace multiplayer
