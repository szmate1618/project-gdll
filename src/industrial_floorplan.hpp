#pragma once

#include "building_sections.hpp"
#include <cstdint>

namespace viewer {
using IndustrialUse=HouseFloorplan::IndustrialKind;
// Both peers reserve the same cold door slots before any building is streamed.
inline constexpr std::uint32_t industrialFloorplanVersion=1;
inline constexpr std::size_t industrialDoorCapacity=2;

// Direct source-object use/activity only; generic industrial buildings remain
// neutral halls and explicit residential or excluded structures retain priority.
IndustrialUse industrialBuildingUse(const Model::BuildingUse& use);
// Specialize an already supported utility shell without inventing storeys,
// entrances, vehicle bays or loading doors. Garages remain open; sufficiently
// roomy workshops/warehouses may receive ground-floor storage and a staff WC.
// Disable service rooms for the safe open fallback after a caller rejects the
// specialized layout's supported navigation; operational roles remain intact.
std::optional<HouseFloorplan> generateIndustrialFloorplan(const Model& model,const HouseSource& source,
    const std::vector<DoorPanel>& entrances,const BuildingSections* sections,bool serviceRooms=true);
}
