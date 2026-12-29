#include "zombie_player_collision.hpp"
#include "zombie_layer.hpp"
#include "collision_box.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
// Living bodies are lateral obstacles, not walkable supports. Their vertical
// spans permit independent storeys and jumping above a body without lifting a
// player/zombie up the other's rounded capsule cap.
std::optional<Contact> cylinders(glm::vec3 feet, float radius, float height,
    glm::vec3 other, float otherRadius, float otherHeight, float skin) {
    if (feet.y >= other.y + otherHeight || feet.y + height <= other.y) return {};
    const glm::vec2 delta(feet.x - other.x, feet.z - other.z);
    const float reach = radius + otherRadius + skin;
    const float squared = glm::dot(delta, delta);
    if (squared >= reach * reach) return {};
    const float distance = std::sqrt(squared);
    const auto normal = distance > 1e-6f ? glm::vec3(delta.x, 0, delta.y) / distance : glm::vec3(1, 0, 0);
    return Contact{normal, other + normal * otherRadius, reach - distance};
}
std::optional<Contact> boxCylinder(const CollisionBox& box, glm::vec3 feet,
    float radius, float height, float skin) {
    const auto bounds = collisionBoxBounds(box, skin);
    if (bounds.first.y >= feet.y + height || bounds.second.y <= feet.y) return {};
    // Extend the cylinder's axis through the query box after the finite-height
    // test. This makes the separating contact horizontal, including slope-tilted prone bodies.
    auto contact = collisionBoxCapsuleContact(box, {feet.x, bounds.first.y - radius - 1, feet.z},
        {feet.x, bounds.second.y + radius + 1, feet.z}, radius, skin);
    if (!contact) return {};
    const float horizontal = glm::length(glm::vec2(contact->normal.x, contact->normal.z));
    if (horizontal < 1e-6f) return {};
    contact->normal = {contact->normal.x / horizontal, 0, contact->normal.z / horizontal};
    contact->depth /= horizontal;
    return contact;
}
bool living(const ZombieLayer& zombies, std::size_t id) {
    if (id >= zombies.instances.size()) return false;
    const auto& instance = zombies.instances[id];
    return !instance.removed && !instance.ragdoll && !instance.downed() && instance.asset < zombies.assets.size();
}
}
CharacterContactSource ZombiePlayerCollision::source() {
    return {this, [](void* context, glm::vec3 feet, float radius, float height, float skin,
        ContactPolicy policy, ContactVisitor visitor) {
        static_cast<ZombiePlayerCollision*>(context)->capsule(feet, radius, height, skin, policy, visitor);
    }, [](void* context, const CollisionBox& query, float skin, ContactPolicy policy, ContactVisitor visitor) {
        static_cast<ZombiePlayerCollision*>(context)->box(query, skin, policy, visitor);
    }};
}
void ZombiePlayerCollision::publishReplicaBody(std::size_t id) {
    if (!replica_ || id >= zombies_.instances.size()) return;
    if (replicaIndex_.population() > zombies_.instances.size()) replicaIndex_.reset(zombies_.instances.size());
    replicaIndex_.growPopulation(zombies_.instances.size());
    if (living(zombies_, id)) replicaIndex_.update(id, glm::vec3(zombies_.instances[id].restRoot[3]));
    else replicaIndex_.erase(id);
}
void ZombiePlayerCollision::candidates(glm::vec3 center, float radius, std::vector<std::size_t>& ids) {
    if (replica_) replicaIndex_.query(center, radius, ids);
    else {
        zombies_.ensureSpatialIndex();
        zombies_.spatialIndex_.query(center, radius, ids);
    }
}
void ZombiePlayerCollision::capsule(glm::vec3 feet, float radius, float height, float skin,
    ContactPolicy policy, ContactVisitor visitor) {
    if (policy == ContactPolicy::zombie) {
        for (const auto& player : zombies_.collisionPlayers_) {
            std::optional<Contact> contact;
            if (player.collisionBox) {
                contact = boxCylinder(*player.collisionBox, feet, radius, height, skin);
                if (contact) contact->normal = -contact->normal;
            } else contact = cylinders(feet, radius, height, player.feet, player.radius, player.height, skin);
            if (contact && !visitor(*contact)) return;
        }
        return;
    }
    if (policy != ContactPolicy::player) return;
    std::vector<std::size_t> ids;
    candidates(feet, radius + ZombieCrowd::bodyRadius + skin, ids);
    for (const auto id : ids) if (living(zombies_, id)) {
        const auto contact = cylinders(feet, radius, height, glm::vec3(zombies_.instances[id].restRoot[3]),
            ZombieCrowd::bodyRadius, ZombieCrowd::bodyHeight, skin);
        if (contact && !visitor(*contact)) return;
    }
}
void ZombiePlayerCollision::box(const CollisionBox& query, float skin, ContactPolicy policy, ContactVisitor visitor) {
    if (policy != ContactPolicy::player) return;
    const auto bounds = collisionBoxBounds(query, skin);
    const auto extent = (bounds.second - bounds.first) * .5f;
    std::vector<std::size_t> ids;
    candidates(query.center, glm::length(glm::vec2(extent.x, extent.z)) + ZombieCrowd::bodyRadius, ids);
    for (const auto id : ids) if (living(zombies_, id)) {
        const auto contact = boxCylinder(query, glm::vec3(zombies_.instances[id].restRoot[3]),
            ZombieCrowd::bodyRadius, ZombieCrowd::bodyHeight, skin);
        if (contact && !visitor(*contact)) return;
    }
}
} // namespace viewer
