#include "zombie_door_collision.hpp"
#include "zombie_layer.hpp"
#include "door_layer.hpp"
#include "box_layer.hpp"
#include "physics_world.hpp"

#include <box3d/box3d.h>
#include <algorithm>
#include <map>
#include <stdexcept>
#include <vector>

namespace viewer {
namespace {
constexpr float radius = ZombieCrowd::bodyRadius, height = ZombieCrowd::bodyHeight;
// Absorb contact slop and the transient compression from a capped player
// impulse at the app's maximum 0.1 s timestep, outside the movement body.
constexpr float contactPadding = .02f;
}
struct ZombieDoorCollision::Impl {
    struct Entry { b3BodyId body; b3ShapeId shape; glm::vec3 feet; };
    std::shared_ptr<PhysicsWorld> world;
    std::map<std::size_t, Entry> bodies;
    std::vector<std::size_t> candidates, selected, movingProps;
    std::vector<b3ContactData> contacts;
    ~Impl() {
        for (const auto& item : bodies) b3DestroyBody(item.second.body);
    }
};

ZombieDoorCollision::ZombieDoorCollision(std::shared_ptr<PhysicsWorld> world) : impl_(std::make_unique<Impl>()) {
    if (!world) throw std::invalid_argument("Zombie door contacts require a shared physics world");
    impl_->world = std::move(world);
}
ZombieDoorCollision::~ZombieDoorCollision() = default;
std::size_t ZombieDoorCollision::count() const { return impl_->bodies.size(); }

void ZombieDoorCollision::prepare(const DoorLayer& doors, ZombieLayer& zombies,
                                  const BoxLayer* boxes, const BoxLayer* items) {
    zombies.ensureSpatialIndex();
    auto& data = *impl_;
    data.selected.clear();
    data.movingProps.clear();
    for (const auto door : doors.activeDoors()) {
        const auto& panel = doors.panel(door);
        const float reach = 2 * panel.halfExtents.x + panel.halfExtents.z + radius + .1f;
        zombies.spatialIndex_.query(panel.hinge, reach, data.candidates);
        for (const auto id : data.candidates) {
            const auto& instance = zombies.instances[id];
            if (instance.removed || instance.ragdoll || instance.downed() || instance.asset >= zombies.assets.size()) continue;
            const auto feet = glm::vec3(instance.restRoot[3]);
            const auto offset = glm::vec2(feet.x - panel.hinge.x, feet.z - panel.hinge.z);
            if (glm::dot(offset, offset) > reach * reach ||
                feet.y > panel.center.y + panel.halfExtents.y + contactPadding ||
                feet.y + height < panel.center.y - panel.halfExtents.y - contactPadding) continue;
            data.selected.push_back(id);
        }
    }
    // A thrown item and a moving crate use the same local proxy as a door.
    // Only awake props need a swept neighborhood. Never create a rigid body
    // for every zombie in the map.
    for (const auto* layer : {boxes, items}) {
        if (!layer) continue;
        for (std::size_t i = 0; i < layer->count(); ++i) {
            if (!layer->active(i) || !layer->prop(i).awake()) continue;
            const auto velocity = layer->velocity(i);
            if (glm::dot(velocity, velocity) < .1f * .1f) continue;
            const auto pose = layer->pose(i);
            const auto travel = velocity * PhysicsWorld::fixedStepSeconds;
            const auto center = pose.center + travel * .5f;
            const float reach = glm::length(pose.halfExtents) + glm::length(travel) * .5f + radius + contactPadding;
            zombies.spatialIndex_.query(center, reach, data.candidates);
            for (const auto id : data.candidates) {
                const auto& z = zombies.instances[id];
                if (z.removed || z.ragdoll || z.downed()) continue;
                const auto feet = glm::vec3(z.restRoot[3]);
                const glm::vec2 offset(feet.x - center.x, feet.z - center.z);
                if (glm::dot(offset, offset) <= reach * reach && feet.y <= center.y + reach &&
                    feet.y + height >= center.y - reach) data.movingProps.push_back(id);
            }
        }
    }
    // Stable body creation/removal order, including zombies shared by several
    // adjacent doorways. Never scan the full city population per physics step.
    std::sort(data.movingProps.begin(), data.movingProps.end());
    data.selected.insert(data.selected.end(), data.movingProps.begin(), data.movingProps.end());
    std::sort(data.selected.begin(), data.selected.end());
    data.selected.erase(std::unique(data.selected.begin(), data.selected.end()), data.selected.end());
    for (auto it = data.bodies.begin(); it != data.bodies.end();) {
        if (std::binary_search(data.selected.begin(), data.selected.end(), it->first)) { ++it; continue; }
        b3DestroyBody(it->second.body);
        it = data.bodies.erase(it);
    }
    for (const auto id : data.selected) {
        const auto feet = glm::vec3(zombies.instances[id].restRoot[3]);
        // Being near an active hinge alone must never move a resting crate.
        const bool propContact = std::binary_search(data.movingProps.begin(), data.movingProps.end(), id);
        const auto mask = doorBodyCategory | (propContact ? interiorBoxCategory : 0);
        const auto found = data.bodies.find(id);
        if (found != data.bodies.end()) {
            auto filter = b3Shape_GetFilter(found->second.shape);
            if (filter.maskBits != mask) {
                filter.maskBits = mask;
                b3Shape_SetFilter(found->second.shape, filter, true);
            }
            if (found->second.feet != feet) {
                b3Body_SetTransform(found->second.body, {feet.x, feet.y, feet.z}, b3Quat_identity);
                // SetTransform does not wake a body. A slowly approaching
                // zombie must still provide door contacts after its proxy slept.
                b3Body_SetAwake(found->second.body, true);
                found->second.feet = feet;
            }
            continue;
        }
        auto definition = b3DefaultBodyDef();
        definition.type = b3_kinematicBody;
        definition.position = {feet.x, feet.y, feet.z};
        const auto body = b3CreateBody(data.world->id(), &definition);
        auto shape = b3DefaultShapeDef();
        shape.filter.categoryBits = zombieDoorBlockerCategory;
        shape.filter.maskBits = mask;
        shape.baseMaterial.friction = 0;
        // resolve() needs pre-solve normal velocity even when the door or
        // prop has no acoustic hit listener. Box3D only samples it on request.
        shape.enableHitEvents = true;
        const b3Capsule capsule{{0, radius, 0}, {0, height - radius, 0}, radius + contactPadding};
        const auto shapeId = b3CreateCapsuleShape(body, &shape, &capsule);
        try {
            data.bodies.emplace(id, Impl::Entry{body, shapeId, feet});
        } catch (...) {
            b3DestroyBody(body);
            throw;
        }
    }
}

void ZombieDoorCollision::resolve(ZombieLayer& zombies, double animationSeconds) {
    auto& contacts = impl_->contacts;
    for (const auto& [id, entry] : impl_->bodies) {
        const auto& z = zombies.instances.at(id);
        if (z.removed || z.ragdoll || z.downed()) continue;
        const auto body = entry.body;
        contacts.resize(b3Body_GetContactCapacity(body));
        const int count = b3Body_GetContactData(body, contacts.data(), static_cast<int>(contacts.size()));
        for (int c = 0; c < count; ++c) {
            const auto& contact = contacts[c];
            const bool isA = B3_ID_EQUALS(b3Shape_GetBody(contact.shapeIdA), body);
            for (int m = 0; m < contact.manifoldCount; ++m) {
                const auto& manifold = contact.manifolds[m];
                float total = 0;
                glm::vec3 offset(0);
                for (int p = 0; p < manifold.pointCount; ++p) {
                    const auto& point = manifold.points[p];
                    // Ignore resting pressure and separation corrections.
                    if (point.normalVelocity >= -.1f || point.totalNormalImpulse <= 0) continue;
                    const auto anchor = isA ? point.anchorA : point.anchorB;
                    total += point.totalNormalImpulse;
                    offset += glm::vec3(anchor.x, anchor.y, anchor.z) * point.totalNormalImpulse;
                }
                if (total <= 0) continue;
                const auto n = manifold.normal;
                const auto impulse = glm::vec3(n.x, n.y, n.z) * (isA ? -total : total);
                const auto center = b3Body_GetWorldCenter(body);
                // Only the prop received the solver reaction. Transfer the
                // opposite impulse from the kinematic proxy to the live rig.
                zombies.applyImpact(id, {impulse, glm::vec3(center.x, center.y, center.z) + offset / total},
                                    animationSeconds);
            }
        }
    }
}
} // namespace viewer
