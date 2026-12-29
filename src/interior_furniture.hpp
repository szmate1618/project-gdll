#pragma once

#include <cstddef>
#include <cstdint>

namespace viewer {
struct HouseFloorplan;
struct HouseApartment;
struct CollisionBox;
class DoorLayer;
class CollisionWorld;
class PhysicsScene;
class GroundItems;

// Furnishes one resident family-house floorplan without apartment metadata.
// The optional world-space clearance must stay empty even under rugs.
std::size_t populateInteriorFurniture(const HouseFloorplan&, const DoorLayer&,
    const CollisionWorld&, PhysicsScene&, GroundItems&, std::uint32_t seed,
    const CollisionBox* clearance = nullptr);
// A fresh placement budget and random stream belong to this stable unit ID.
// Shared circulation and rooms owned by other apartments are never furnished.
std::size_t populateApartmentFurniture(const HouseFloorplan&, const HouseApartment&, const DoorLayer&,
    const CollisionWorld&, PhysicsScene&, GroundItems&, std::uint32_t seed);
}
