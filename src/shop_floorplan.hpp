#pragma once

#include "building_sections.hpp"
#include <cstdint>

namespace viewer {
using ShopUse = HouseFloorplan::ShopKind;
// Peers generate shop partitions and reserve the same cold DoorLayer slots.
inline constexpr std::uint32_t shopFloorplanVersion = 1;
inline constexpr std::size_t shopDoorCapacity = 2;

// Direct source-object evidence only. Explicit residential/utility uses retain
// their existing priority; unrelated retail categories do not become groceries.
ShopUse smallShopUse(const Model::BuildingUse& use);
// Ground-floor specialization of a supported utility layout, in runtime metres.
// Original upper floors, lower entrances and complex sections remain intact.
// Small or awkward shops retain an open sales floor when service rooms cannot
// fit safely; a rejected shop candidate leaves utility fallback to the caller.
std::optional<HouseFloorplan> generateShopFloorplan(const Model& model, const HouseSource& source,
    const std::vector<DoorPanel>& entrances, const BuildingSections* sections);
}
