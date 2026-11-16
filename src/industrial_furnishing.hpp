#pragma once

#include <cstddef>
#include <cstdint>

namespace viewer {
struct HouseFloorplan;
class DoorLayer;
class CollisionWorld;
class PhysicsScene;
class GroundItems;

// Furnishes explicitly classified operational rooms on supported floors.
// The caller owns once-per-session/reset state. GroundItems owns the native
// physical fixtures and their independent supported contents.
std::size_t populateIndustrialFurniture(const HouseFloorplan&,const DoorLayer&,
    const CollisionWorld&,PhysicsScene&,GroundItems&,std::uint32_t seed);
}
