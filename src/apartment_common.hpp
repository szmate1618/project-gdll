#pragma once

#include "door_geometry.hpp"
#include <vector>

namespace viewer {
struct HouseFloorplan;
// Append fixed, box-built shared-space details after apartment metadata and
// layout geometry exist. Inputs and output use world Y-up metres. The exterior
// descriptors are borrowed only during construction to protect entrance swings.
void appendApartmentCommonGeometry(HouseFloorplan& plan, const std::vector<DoorPanel>& exteriorDoors);
}
