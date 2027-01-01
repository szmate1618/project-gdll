#pragma once

#include "house_navigation_geometry.hpp"
#include <cstdint>
#include <map>
#include <optional>

namespace viewer {
struct HouseFloorplan;
struct DoorPanel;
class DoorLayer;
class CollisionWorld;

struct HouseNavigationWaypoint {
    glm::vec3 point;
    std::optional<std::size_t> door;
    // The leg ending here uses this flight, in either direction.
    std::optional<std::size_t> stair{};
};
struct HouseNavigationPath {
    enum class Travel { inside, entering, leaving };
    std::optional<std::size_t> room;
    std::vector<HouseNavigationWaypoint> points;
    // Recheck the direct approach on fresh sightings, even for a stationary target.
    bool checkFixtures = false;
    Travel travel = Travel::inside;
};

// One static graph per resident floorplan. Edges within concave rooms include
// clearance waypoints; stair edges retain their actual bottom/top centerlines.
class HouseNavigationGraph {
public:
    enum class Kind { RoomCenter, Door, RampBottom, RampTop };
    struct Node { Kind kind; glm::vec3 point; std::size_t storey; std::optional<std::size_t> door; };
    struct Edge { std::size_t to; float length; std::vector<glm::vec3> points; };
    HouseNavigationGraph(const HouseFloorplan& plan, const DoorLayer& doors,
                         const CollisionWorld& world, std::uint64_t generation);
    // Spaces must come from this same layout. Support and doors are always
    // resolved against the supplied world, even after candidate validation.
    HouseNavigationGraph(const HouseFloorplan& plan, const DoorLayer& doors,
                         const CollisionWorld& world, std::uint64_t generation,
                         const HouseNavigationSpaces& spaces);
    // During generation the exterior descriptors are available before live doors.
    HouseNavigationGraph(const HouseFloorplan& plan, const std::vector<DoorPanel>& exterior,
                         const CollisionWorld& support);
    std::uint64_t generation() const { return generation_; }
    const std::vector<Node>& nodes() const { return nodes_; }
    const std::vector<std::vector<Edge>>& edges() const { return edges_; }
    std::optional<std::size_t> roomAt(glm::vec3 point) const;
    bool walkable(std::size_t room, glm::vec2 point) const { return rooms_.at(room).geometry.walkable(point); }
    std::size_t roomCenterNode(std::size_t room) const { return rooms_.at(room).center; }
    // A street route joins the interior graph at a supported exterior door.
    // Leaving ends beyond the door, with no room to search. Entering ends
    // in the evidence room. A retry can prefer a less congested crossing.
    HouseNavigationPath route(glm::vec3 from, glm::vec3 sound,
                              const HouseNavigationWaypoint* congested = nullptr,
                              HouseNavigationPath::Travel travel = HouseNavigationPath::Travel::inside) const;
    bool clearFloorSegment(glm::vec3 from, glm::vec3 to) const;
    bool fixtureBlocksApproach(glm::vec3 from, glm::vec3 observed) const;
    // Connect actual feet to the first crossing and the last exit to a
    // supported local destination without requiring a visit to a room hub.
    void shortenApproach(HouseNavigationPath& path, glm::vec3 from) const;
    bool finishInRoom(HouseNavigationPath& path, glm::vec3 from, glm::vec3 destination) const;
    // At the far anchor, a turn toward the hinge can cross the open leaf.
    void clearDoorTurn(HouseNavigationPath& path, std::size_t anchor, const DoorLayer& doors) const;
    // Empty when a direct approach is clear or no supported detour exists.
    HouseNavigationPath pursuit(glm::vec3 from, glm::vec3 observed, glm::vec2 velocity,
                                const HouseNavigationWaypoint* congested = nullptr,
                                HouseNavigationPath::Travel travel = HouseNavigationPath::Travel::inside) const;
    // Every requested exterior door needs an approach, and every room must be
    // reachable from an exterior entrance through supported graph edges.
    bool reachesAllRooms(const std::vector<std::size_t>& exteriorDoors) const;
private:
    template<class Exterior> void build(const HouseFloorplan& plan, const CollisionWorld& world,
                                        const HouseNavigationSpaces& spaces, Exterior exterior);
    struct Member { std::size_t node; glm::vec3 anchor; };
    struct Room { HouseNavigationRoom geometry; std::size_t center; std::vector<Member> members; };
    struct Ramp { std::size_t bottom, top; std::vector<glm::vec2> polygon; };
    struct Entrance {
        std::size_t node;
        glm::vec3 outward;
        std::vector<glm::vec3> approach; // Supported ground, sill to street.
        float cost(glm::vec3 sill, glm::vec3 outside) const;
        std::size_t approachPointCount(glm::vec3 sill, glm::vec3 outside) const;
    };
    using Starts = std::map<std::size_t, std::vector<glm::vec3>>;
    Starts indoorStarts(glm::vec3 from) const;
    std::size_t addNode(Node node);
    void connect(std::size_t from, std::size_t to, std::vector<glm::vec3> points);
    std::vector<Node> nodes_;
    std::vector<std::vector<Edge>> edges_;
    std::vector<Room> rooms_;
    std::vector<Ramp> ramps_;
    std::vector<Entrance> entrances_;
    std::vector<HouseNavigationObstacle> fixtures_;
    std::uint64_t generation_;
};

} // namespace viewer
