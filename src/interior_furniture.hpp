#pragma once

#include <cstddef>
#include <cstdint>

namespace viewer {
struct HouseFloorplan;
class DoorLayer;
class CollisionWorld;
class PhysicsScene;
class GroundItems;

// Furnishes one resident residential floorplan. The caller owns the once-per-
// building lifecycle; items remain physical and retain their native prototypes.
std::size_t populateInteriorFurniture(const HouseFloorplan&, const DoorLayer&,
    const CollisionWorld&, PhysicsScene&, GroundItems&, std::uint32_t seed);
}
