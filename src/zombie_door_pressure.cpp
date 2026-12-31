#include "zombie_door_pressure.hpp"
#include "door_layer.hpp"
#include "physics_world.hpp"
#include "zombie_layer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace viewer {
namespace {
constexpr std::size_t budget = 16;
constexpr float rearWeights[] = {1.f, .7f, .49f};
constexpr float fullPush = 230.f, maximumForce = 800.f; // N
constexpr float buildSeconds = .2f;
constexpr float spacing = 2 * ZombieCrowd::bodyRadius + .01f;
constexpr int refreshSteps = 6; // 10 Hz at the fixed 60 Hz solve

glm::vec3 feet(const ZombieLayer& zombies, std::size_t id) {
    return glm::vec3(zombies.instances[id].restRoot[3]);
}

void nearestBodies(ZombieLayer& zombies, const DoorPanel& panel, std::vector<std::size_t>& ids) {
    const auto center = panel.center - glm::vec3(0, panel.halfExtents.y, 0);
    zombies.queryLivingNear(center, 3.f, ids);
    if (ids.size() <= budget) return;
    const auto key = [&](std::size_t id) {
        const auto offset = feet(zombies, id) - center;
        return std::pair{glm::dot(offset, offset), id};
    };
    std::partial_sort(ids.begin(), ids.begin() + budget, ids.end(),
                      [&](auto a, auto b) { return key(a) < key(b); });
    ids.resize(budget);
}

bool pushing(const ZombieLayer& zombies, std::size_t id) {
    if (id >= zombies.instances.size()) return false;
    const auto& z = zombies.instances[id];
    if (z.removed || z.ragdoll || z.staggered() || z.falling) return false;
    const auto* b = zombies.behaviors.find(id);
    return b && !b->perceptionSuspended &&
        (b->state == ZombieState::chasing || b->state == ZombieState::investigating ||
         b->state == ZombieState::houseInvestigating || b->state == ZombieState::searching);
}

bool connected(glm::vec3 ahead, glm::vec3 behind, glm::vec3 into, const CollisionWorld& scene) {
    const auto d = ahead - behind;
    constexpr glm::vec3 chest(0, 1.2f, 0);
    return glm::dot(d, into) >= .15f && std::abs(d.y) <= .45f &&
        d.x * d.x + d.z * d.z <= spacing * spacing && scene.lineOfSight(ahead + chest, behind + chest);
}
} // namespace

void ZombieDoorPressure::contact(std::size_t door, std::size_t zombie, glm::vec3 point) {
    loads_[door].front.push_back({zombie, point});
}

void ZombieDoorPressure::apply(DoorLayer& doors, ZombieLayer& zombies, const ZombieCrowd& crowd,
                               const CollisionWorld& scene) {
    for (auto it = loads_.begin(); it != loads_.end();) {
        auto& load = it->second;
        if (load.front.empty()) {
            it = loads_.erase(it);
            continue;
        }
        press(it->first, load, doors, zombies, crowd, scene);
        load.front.clear();
        ++it;
    }
}

void ZombieDoorPressure::press(std::size_t door, Load& load, DoorLayer& doors, ZombieLayer& zombies,
                               const ZombieCrowd& crowd, const CollisionWorld& scene) {
    const auto& panel = doors.panel(door);
    // Only the roster is cached. Current movement, contact and obstruction
    // are rechecked every solve, even between 10 Hz neighborhood queries.
    if (load.refresh == 0) {
        nearestBodies(zombies, panel, load.nearby);
        load.refresh = refreshSteps;
    }
    --load.refresh;
    const auto turn = glm::angleAxis(-doors.angle(door), glm::vec3(0, 1, 0));
    const auto into = turn * (panel.inward ? panel.outward : -panel.outward);
    const glm::vec2 direction(into.x, into.z);
    struct Link {
        std::size_t id, against;
        glm::vec3 point;
        float effort;
        int row;
    };
    std::array<Link, budget> links;
    std::size_t count = 0;
    for (const auto& front : load.front) {
        if (count == budget) break;
        links[count++] = {front.zombie, 0, front.point, 0, 0};
    }
    for (const auto id : load.nearby) {
        if (count == budget) break;
        const auto* push = crowd.push(id);
        if (!push || !pushing(zombies, id)) continue;
        const float effort = glm::dot(push->effort, direction);
        if (effort <= 0) continue; // Includes attempts to back up for a swing.
        if (std::any_of(load.front.begin(), load.front.end(), [id](auto f) { return id == f.zombie; })) continue;
        links[count++] = {id, push->against, {}, effort, -1};
    }

    // Expand one row at a time. A follower has one blocker and can join
    // exactly once, even when two queues merge at a narrow door.
    float total = 0;
    glm::vec3 weightedPoint(0);
    int row = 0;
    for (const float weight : rearWeights) {
        bool added = false;
        for (std::size_t i = 0; i < count; ++i) {
            auto& follower = links[i];
            if (follower.row >= 0) continue;
            for (std::size_t j = 0; j < count; ++j) {
                const auto& ahead = links[j];
                if (ahead.row != row || follower.against != ahead.id) continue;
                if (!connected(feet(zombies, ahead.id), feet(zombies, follower.id), into, scene)) break;
                follower.row = row + 1;
                follower.point = ahead.point;
                total += weight * follower.effort;
                weightedPoint += weight * follower.effort * ahead.point;
                added = true;
                break;
            }
        }
        if (!added) break;
        ++row;
    }

    // Ramp up over sustained contact but drop lost contributions immediately.
    // The effort-weighted application point preserves the combined hinge moment.
    const float requested = std::min(maximumForce, fullPush * total);
    load.force = std::min(requested, load.force + requested * PhysicsWorld::fixedStepSeconds / buildSeconds);
    if (total > 0) doors.applyForce(door, into * load.force, weightedPoint / total);
}
} // namespace viewer
