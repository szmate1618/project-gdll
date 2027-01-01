#pragma once

#include "collision_box.hpp"
#include "model.hpp"
#include <functional>
#include <map>
#include <memory>
#include <limits>

namespace viewer {
class BoxLayer;
class DoorLayer;
class CollisionWorld;
class PhysicsScene;
class GroundItems;
class FloorplanLayer;
struct HouseFloorplan;
class PlayerInventory;

// Immutable scene and doors are borrowed. Family houses populate once per
// session; apartment contents activate independently around nearby observers.
class InteriorObjects {
public:
    InteriorObjects(const Model& model, const DoorLayer& doors, std::uint32_t seed);
    ~InteriorObjects();
    InteriorObjects(const InteriorObjects&) = delete;
    InteriorObjects& operator=(const InteriorObjects&) = delete;
    std::size_t populate(std::size_t door, const CollisionWorld& collision,
                         PhysicsScene& scene, BoxLayer& boxes);
    // Reserve world-space room for future arrivals without triggering furnishing.
    // Replaces the previous mission's reservations, keyed by house name.
    void setHouseClearance(std::map<std::string,CollisionBox> clearance);
    // Authoritative streaming runs before furnishing and physics. A room
    // unloads as a unit so stacked props never lose their supports mid-solve.
    static void stream(FloorplanLayer& floors, GroundItems& items, BoxLayer& boxes,
                       const PlayerInventory& catalog, const std::vector<glm::vec3>& observers,
                       const std::vector<glm::vec3>& support,
                       const std::function<bool(const HouseFloorplan&)>& releaseOthers = {});
    static void activate(const FloorplanLayer& floors, GroundItems& items, BoxLayer& boxes,
                         const PlayerInventory& catalog);
    // Call after streaming, including on steps with no floorplan changes.
    // Only approaching players request contents. A pin or a support point
    // can keep the structure resident without spawning any physical objects.
    std::size_t furnish(const FloorplanLayer& floorplans, const CollisionWorld& collision,
                        PhysicsScene& scene, BoxLayer& boxes, GroundItems& items,
                        std::size_t maximumBoxes = std::numeric_limits<std::size_t>::max(),
                        const std::vector<glm::vec3>& observers = {});
    // Checkpoint the rooms that have issued their contents, even if all
    // items have since been removed or carried to another location.
    void captureFurniture(std::vector<std::string>& buildings,std::vector<std::string>& apartments) const;
    void restoreFurniture(const std::vector<std::string>& buildings,const std::vector<std::string>& apartments);
    void resetFurniture();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace viewer
