#pragma once
#include "procedural_race.hpp"
#include <string>

namespace multiplayer {
struct Options;
// Authority's generator settings. Clients receive canonical terrain/course data
// and resolve the selected vehicle from fingerprinted local definitions.
struct ProceduralRaceDescriptor {
    std::uint32_t version = viewer::proceduralRaceVersion, seed = 42, laps = 3, players = 8;
    std::string vehicle;
};
void validateProceduralRaceDescriptor(const ProceduralRaceDescriptor& descriptor);
void configureProceduralRaceSession(Options& options, const ProceduralRaceDescriptor& descriptor);
viewer::ProceduralRace generateSessionRace(const ProceduralRaceDescriptor& descriptor);
viewer::ProceduralRace buildSessionRace(const ProceduralRaceDescriptor& descriptor,
                                       const viewer::ProceduralRaceData& data);
} // namespace multiplayer
