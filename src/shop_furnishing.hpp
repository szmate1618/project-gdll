#pragma once

#include <cstddef>
#include <cstdint>

namespace viewer {
struct HouseFloorplan;
class DoorLayer;
class CollisionWorld;
class PhysicsScene;
class GroundItems;

// Populate one newly activated, explicitly classified shop. All coordinates
// are runtime Y-up metres. The caller owns once-per-session/reset state; native
// prototypes and independent physical bodies survive through GroundItems.
std::size_t populateShopFurniture(const HouseFloorplan&, const DoorLayer&,
    const CollisionWorld&, PhysicsScene&, GroundItems&, std::uint32_t seed);
}
