#pragma once
#include "map_source.hpp"
#include "scent_grid.hpp"
#include <filesystem>
#include <memory>

namespace viewer {
class DogLayer;
class BuildingFootprints;
namespace navmesh_path { class Mesh; }
struct DogHunting {
    enum class Phase { travel, search, returning };
    Phase phase = Phase::travel;
    // Keep the scent choice through local search, when target is a search leg.
    ScentGrid::Cell peak, destination;
    double nextCheck = 0;
    bool strongScent = false;
    int searchLegs = 0;
    float stalledSeconds = 0;
};
// Authority only. Missing companion navigation leaves ordinary dog behavior
// available; a present but invalid cache is an error, as for scenario travel.
void configureDogHunting(DogLayer& dogs, const MapSource& map,
                         const BuildingFootprints& footprints,
                         std::shared_ptr<const navmesh_path::Mesh> sharedMesh = {});
} // namespace viewer
