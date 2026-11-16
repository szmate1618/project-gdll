#pragma once

#include "building_shell.hpp"
#include "house_layout.hpp"

namespace viewer {
// Fit storage and optionally a staff toilet beside a shop/workshop/warehouse
// main room. Coordinates are building-axis metres. All original entrances and
// stair approaches remain in the main room; generated facade doors never imply
// private, delivery or staff access. Unfittable service rooms leave the caller's
// original open layout intact.
std::optional<house_layout::Layout> fitUtilityServiceRooms(const house_layout::Layout& original,
    const building_shell::Shell& shell, const std::vector<house_layout::Entrance>& entrances,
    const std::vector<house_layout::Rectangle>& windows, float floor, HouseRoom::Purpose mainPurpose);
}
