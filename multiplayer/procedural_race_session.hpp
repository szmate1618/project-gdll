#pragma once
#include "procedural_race.hpp"
#include <string>

namespace multiplayer {
struct Options;
// Complete portable input to the versioned terrain generator. Clients resolve
// the selected vehicle from their local, fingerprinted vehicle definitions.
struct ProceduralRaceDescriptor {
    std::uint32_t version = viewer::proceduralRaceVersion, seed = 42, laps = 3, players = 8;
    std::string vehicle;
};
void validateProceduralRaceDescriptor(const ProceduralRaceDescriptor& descriptor);
void configureProceduralRaceSession(Options& options, const ProceduralRaceDescriptor& descriptor);
viewer::ProceduralRace generateSessionRace(const ProceduralRaceDescriptor& descriptor);
} // namespace multiplayer
