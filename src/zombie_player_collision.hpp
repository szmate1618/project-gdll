#pragma once
#include "collision_world.hpp"
#include "zombie_spatial_index.hpp"

namespace viewer {
class ZombieLayer;

// Borrowed by CollisionWorld; this object and the zombie layer must outlive its
// queries. The authority reuses the population's living-body grid. Replicas
// maintain only published body positions, without initializing simulation AI,
// hit geometry, crowd or navigation state for hidden population slots.
class ZombiePlayerCollision {
public:
    explicit ZombiePlayerCollision(ZombieLayer& zombies, bool replica = false)
        : zombies_(zombies), replica_(replica) {}
    ZombiePlayerCollision(const ZombiePlayerCollision&) = delete;
    ZombiePlayerCollision& operator=(const ZombiePlayerCollision&) = delete;
    CharacterContactSource source();
    void publishReplicaBody(std::size_t id);
private:
    void candidates(glm::vec3 center, float radius, std::vector<std::size_t>& ids);
    void capsule(glm::vec3 feet, float radius, float height, float skin, ContactPolicy policy, ContactVisitor visitor);
    void box(const CollisionBox& box, float skin, ContactPolicy policy, ContactVisitor visitor);
    ZombieLayer& zombies_;
    bool replica_;
    ZombieSpatialIndex replicaIndex_;
};
} // namespace viewer
