#pragma once
#include "building_sections.hpp"

namespace viewer {
// Explicit industrial/garage uses select open layouts before geometric family,
// apartment and low-rise heuristics. Original levels are the only floor-count
// evidence; generated facade windows are deliberately ignored.
std::optional<HouseFloorplan> generateUtilityFloorplan(const Model& model,const HouseSource& source,
    const std::vector<DoorPanel>& entrances,const BuildingSections* sections);
}
