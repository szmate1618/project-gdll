#pragma once

#include <cstddef>
#include <cstdint>

namespace viewer {
struct HouseFloorplan;
struct HouseApartment;
class DoorLayer;
class CollisionWorld;
class PhysicsScene;
class GroundItems;

// Furnishes one resident family-house floorplan without apartment metadata.
// The caller owns its lifecycle; items retain their native prototypes.
std::size_t populateInteriorFurniture(const HouseFloorplan&, const DoorLayer&,
    const CollisionWorld&, PhysicsScene&, GroundItems&, std::uint32_t seed);
// A fresh placement budget and random stream belong to this stable unit ID.
// Shared circulation and rooms owned by other apartments are never furnished.
std::size_t populateApartmentFurniture(const HouseFloorplan&, const HouseApartment&, const DoorLayer&,
    const CollisionWorld&, PhysicsScene&, GroundItems&, std::uint32_t seed);
}
