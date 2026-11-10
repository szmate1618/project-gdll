#pragma once
#include "building_sections.hpp"

namespace viewer {
// Explicit use or strong activity tags select open nonresidential layouts before
// geometric heuristics. The original category is retained. Original levels are
// the only floor-count evidence; generated facade rows cannot invent storeys.
std::optional<HouseFloorplan> generateUtilityFloorplan(const Model& model,const HouseSource& source,
    const std::vector<DoorPanel>& entrances,const BuildingSections* sections);
}
