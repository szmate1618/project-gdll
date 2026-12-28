#pragma once

#include <glm/vec3.hpp>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace viewer {

enum class ZombieRouteMode : std::uint8_t { once, patrol, circular };

// Each stop is a required endpoint, distinct from optional navmesh corners.
// The waypoint index is relative to this actor's single allocation.
struct ZombieRouteStop {
    glm::vec3 feet;
    std::uint32_t waypoint = 0;
    std::uint32_t polygon = 0;
};

// The first destination is already indexed by population ID. Only routes
// with further stops or a return trip need this additional placement data.
struct ZombieRouteContinuation {
    std::size_t id;
    ZombieRouteMode mode;
    std::vector<glm::vec3> remaining; // Fixed feet in world metres, excluding the implicit return to spawn.
};

} // namespace viewer
