#pragma once

#include <glm/vec3.hpp>
#include <cstddef>
#include <map>
#include <vector>

namespace viewer {
class CollisionWorld;
class DoorLayer;
class ZombieCrowd;
struct ZombieLayer;

// Simulation-thread loads. Submit the currently planted hands and bodies,
// then apply once before the shared fixed solve. No pushes survive a gap.
class ZombieDoorPressure {
public:
    void contact(std::size_t door, std::size_t zombie, glm::vec3 point);
    void apply(DoorLayer& doors, ZombieLayer& zombies, const ZombieCrowd& crowd, const CollisionWorld& scene);

private:
    struct Front { std::size_t zombie; glm::vec3 point; };
    struct Load {
        std::vector<Front> front;
        std::vector<std::size_t> nearby;
        int refresh = 0;
        float force = 0;
    };
    void press(std::size_t door, Load& load, DoorLayer& doors, ZombieLayer& zombies,
               const ZombieCrowd& crowd, const CollisionWorld& scene);
    std::map<std::size_t, Load> loads_;
};
} // namespace viewer
