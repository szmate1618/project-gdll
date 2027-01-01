#pragma once

#include "house_floorplan.hpp"
#include "stair_geometry.hpp"
#include <functional>
#include <map>
#include <memory>
#include <optional>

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
    // Called only for a building that would otherwise unload. Returning
    // false retains its geometry and doors for an ongoing interaction.
    using ReleaseContents = std::function<bool(const HouseFloorplan&)>;
    // Physics support (including sleeping zombie parts) can retain an existing
    // interior without causing new layouts to be generated.
    void update(const std::vector<glm::vec3>& observers,
                const std::vector<glm::vec3>& physicsSupport = {},
                const ReleaseContents& release = {});
    // Mission-owned spawn/target interiors must exist even behind closed doors.
    // Replacing this list releases residency to the ordinary streaming policy.
    void pinBuildings(const std::vector<std::string>& buildings);
    // Load mission pins and indoor return points without evicting the live field.
    void loadRequired(const std::vector<glm::vec3>& returns = {});
    // A cold checkpoint can classify positions against the indexed shell
    // without generating any layouts. Missing/rejected interiors stay live.
    std::optional<std::string> unloadedInterior(glm::vec3 center) const;
    bool unloaded(const std::string& building) const;
    std::uint64_t revision() const;
    std::size_t residentCount() const;
    const std::map<std::string, HouseFloorplan>& resident() const;
    bool isRendered(const std::string& building) const;
    const Model& renderModel() const;
    const std::vector<StairFlight>& stairs() const; // Visible flights, valid until the next update.
    const std::map<std::size_t, std::size_t>& doorDraws() const; // Render draw -> stable door ID.
    const DoorLayer& doors() const;
    const BuildingFootprints& footprints() const;
    // Resident interiors only. Includes authored plans without a traceable shell.
    std::optional<std::string> navigationHouse(glm::vec3 point) const;
    const HouseNavigationGraph* navigationGraph(const std::string& building) const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace viewer
