#pragma once
#include <glm/glm.hpp>
#include <memory>
#include <utility>
#include <vector>

namespace viewer {
struct HouseFloorplan;
struct HousePassage;
// Overlapping boundaries between common rooms with no partition wall.
std::vector<HousePassage> commonRoomPassages(const HouseFloorplan& plan);
// Union of rooms joined by explicit wall-free section seams on one floor.
// Boundary segments retain real walls and courtyard edges; no convex hull or
// bounding rectangle is used. Logical room identities remain unchanged.
struct HouseNavigationSpace {
    std::vector<std::vector<glm::vec2>> regions;
    std::vector<std::pair<glm::vec2,glm::vec2>> walls;
    std::vector<std::vector<glm::vec2>> blocked;
    struct Link { std::size_t to; float length; };
    std::vector<glm::vec2> waypoints;
    std::vector<std::vector<Link>> links;
};
// Indexed by logical room. Rooms joined across open seams share immutable geometry.
using HouseNavigationSpaces = std::vector<std::shared_ptr<const HouseNavigationSpace>>;
HouseNavigationSpaces prepareHouseNavigationSpaces(const HouseFloorplan& plan);
// Prepared synchronously before the shared immutable space is published.
void prepareHouseNavigationVisibility(const std::shared_ptr<HouseNavigationSpace>& space);
}
