#pragma once

#include "model.hpp"
#include <memory>
#include <limits>

namespace viewer {
class BoxLayer;
class DoorLayer;
class CollisionWorld;
class PhysicsScene;
class GroundItems;
class FloorplanLayer;

// Immutable scene and doors are borrowed. Resident buildings are populated once
// per session; residential furniture takes priority over generic box clutter.
class InteriorObjects {
public:
    InteriorObjects(const Model& model, const DoorLayer& doors, std::uint32_t seed);
    ~InteriorObjects();
    InteriorObjects(const InteriorObjects&) = delete;
    InteriorObjects& operator=(const InteriorObjects&) = delete;
    std::size_t populate(std::size_t door, const CollisionWorld& collision,
                         PhysicsScene& scene, BoxLayer& boxes);
    // Called after floorplan streaming, including pinned mission interiors.
    // Buildings without usable household furnishings receive legacy boxes.
    std::size_t furnish(const FloorplanLayer& floorplans, const CollisionWorld& collision,
                        PhysicsScene& scene, BoxLayer& boxes, GroundItems& items,
                        std::size_t maximumBoxes = std::numeric_limits<std::size_t>::max());
    // Mission retries clear ground items while keeping the world and crate IDs.
    void resetFurniture();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace viewer
