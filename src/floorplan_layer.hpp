#pragma once

#include "house_floorplan.hpp"
#include "stair_geometry.hpp"
#include <map>
#include <memory>

namespace viewer {
class CollisionWorld;
class DoorLayer;
class BuildingFootprints;
class HouseNavigationGraph;
// Immutable map and shared doors/collision must outlive this layer. Only source
// draw references and an entrance grid exist until an observer approaches
// an open door, open/broken window or permanent crawl gap.
// Install any interactive windows before constructing this layer.
class FloorplanLayer {
public:
    FloorplanLayer(const Model& model, DoorLayer& doors, CollisionWorld& collision);
    ~FloorplanLayer();
    FloorplanLayer(const FloorplanLayer&) = delete;
    FloorplanLayer& operator=(const FloorplanLayer&) = delete;
    // Physical support points retain existing interiors without opening or
    // generating additional buildings. Points include sleeping corpse parts.
    void update(const std::vector<glm::vec3>& observers,
                const std::vector<glm::vec3>& physicsSupport = {});
    // Mission-owned spawn/target interiors must exist even behind closed doors.
    // Replacing this list releases residency to the ordinary streaming policy.
    void pinBuildings(const std::vector<std::string>& buildings);
    std::uint64_t revision() const;
    std::size_t residentCount() const;
    const std::map<std::string, HouseFloorplan>& resident() const;
    bool isRendered(const std::string& building) const;
    const Model& renderModel() const;
    const std::vector<StairFlight>& stairs() const; // Visible flights, valid until the next update.
    const std::map<std::size_t, std::size_t>& doorDraws() const; // Render draw -> stable door ID.
    const DoorLayer& doors() const;
    const BuildingFootprints& footprints() const;
    const HouseNavigationGraph* navigationGraph(const std::string& building) const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace viewer
