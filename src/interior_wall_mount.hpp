#pragma once

namespace viewer {
class CollisionWorld;
struct CollisionBox;

// Full back-face support by a nearby static vertical wall. The item's local
// -Z side faces the wall; room polygons and dynamic props are not support.
bool furnitureWallSupport(const CollisionWorld& collision, const CollisionBox& box);
}
