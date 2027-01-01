#pragma once

#include <glm/glm.hpp>
#include <optional>
#include <vector>
#include "house_navigation_space.hpp"

namespace viewer {
class CollisionWorld;

// A fixed walking obstruction, independent of room boundaries and door panels.
// The padded bounds reject distant footprints before testing their edges.
class HouseNavigationObstacle {
public:
    HouseNavigationObstacle(float floor, const std::vector<glm::vec2>& footprint);
    bool blocks(glm::vec3 from, glm::vec3 to) const;
private:
    float floor_;
    glm::vec2 low_, high_;
    std::vector<glm::vec2> footprint_;
};

// Static same-storey walking space. Ramp footprints and incoming floor openings
// are excluded; ramp endpoints are reached through separate landing anchors.
struct HouseNavigationRoom {
    std::vector<glm::vec2> polygon;
    std::vector<std::vector<glm::vec2>> blocked;
    float floor = 0;
    std::shared_ptr<const HouseNavigationSpace> space{};
    bool walkable(glm::vec2 point) const;
    bool clearSegment(glm::vec2 from, glm::vec2 to) const;
    std::optional<glm::vec3> center(const std::vector<glm::vec2>& anchors, const CollisionWorld& world) const;
    std::vector<glm::vec3> path(glm::vec2 from, glm::vec2 to) const;
};

} // namespace viewer
