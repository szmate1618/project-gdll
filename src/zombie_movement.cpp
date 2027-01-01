#include "zombie_update_profile.hpp"
#include "zombie_movement.hpp"
#include "collision_world.hpp"
#include "door_collision.hpp"
#include "zombie_crowd.hpp"
#include "character_step.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

namespace viewer {
namespace {
constexpr float radius = ZombieCrowd::bodyRadius, height = ZombieCrowd::bodyHeight;
constexpr float skin = .002f, tolerance = .0001f;
constexpr float wallClearance = zombieWallClearanceMeters;
constexpr float maxSegment = radius / 3;
constexpr int maxSegments = 2048, resolutionIterations = 4;
constexpr float minNormalY = .70710678f;

float horizontalDistance(glm::vec3 a, glm::vec3 b) {
    return glm::length(glm::vec2(a.x - b.x, a.z - b.z));
}

bool blocking(const Contact& contact, glm::vec3 feet) {
    if (contact.depth <= tolerance) return false;
    // Feet follow rendered terrain, not the elevated bottom of a capsule on a
    // slope. Supporting floors are allowed; low rails/props are still obstacles.
    if (contact.terrainSupport && contact.normal.y >= minNormalY) return false;
    if (contact.normal.y > .7f && contact.point.y <= feet.y + skin + tolerance) return false;
    return true;
}

auto key(const Contact& c) {
    return std::make_tuple(c.depth, c.normal.x, c.normal.y, c.normal.z,
                           c.point.x, c.point.y, c.point.z, c.terrain);
}

std::optional<Contact> blockingContact(glm::vec3 feet,const CollisionWorld& world,float padding,bool any,
                                       ContactCandidates* cache,std::optional<glm::vec3>* doorContact,bool collidePlayers) {
    struct Selection {
        glm::vec3 feet;
        bool any;
        std::optional<Contact> deepest;
        std::optional<glm::vec3>* doorContact;
    } selection{feet,any,std::nullopt,doorContact};
    world.visitContacts(feet,radius,height,padding,wallClearance,{&selection,[](void* context,const Contact& contact) {
        auto& selected=*static_cast<Selection*>(context);
        if (contact.door && selected.doorContact && !*selected.doorContact)
            *selected.doorContact=contact.point;
        if (!blocking(contact,selected.feet)) return true;
        if (!selected.deepest || key(contact)>key(*selected.deepest)) selected.deepest=contact;
        return !selected.any;
    }},cache,collidePlayers ? ContactPolicy::zombie : ContactPolicy::zombieEnvironment);
    return selection.deepest;
}

bool clear(glm::vec3 feet,const CollisionWorld& world,float padding=0,ContactCandidates* cache=nullptr,
           std::optional<glm::vec3>* doorContact=nullptr,bool collidePlayers=true) {
    return !blockingContact(feet,world,padding,true,cache,doorContact,collidePlayers);
}

float standingHeight(const GroundHit& hit) {
    if (hit.terrain) return hit.height;
    return hit.height + (radius * (1 / hit.normal.y - 1) + skin / hit.normal.y);
}

std::optional<glm::vec3> standingSupport(glm::vec3 above, const CollisionWorld& world) {
    // Limit the search to this storey, including a body wedged in a sitting pose.
    const auto hit = world.walkingGroundAt(above.x, above.z, above.y - 1.15f, above.y + .05f);
    if (!hit || hit->normal.y < minNormalY) return {};
    above.y = standingHeight(*hit);
    return above;
}

bool separateHorizontally(glm::vec3& feet, const Contact& contact, float margin = 0) {
    const glm::vec2 normal(contact.normal.x, contact.normal.z);
    const float squared = glm::dot(normal, normal);
    if (squared < 1e-6f) return false; // Ceiling or top of a low obstacle; no climbing.
    const auto correction = normal * ((contact.depth + margin) / squared);
    feet.x += correction.x;
    feet.z += correction.y;
    return true;
}

enum class Support { checkContacts, clearDescent, drop };

Support support(glm::vec3& feet, const CollisionWorld& world, float startY, WalkingGroundCache* cache,
                ContactCandidates* contacts,std::optional<glm::vec3>* doorContact,bool collidePlayers) {
    const auto hit = world.walkingGroundAt(feet.x, feet.z,
        std::numeric_limits<float>::lowest(), startY + zombieStepHeight, cache);
    if (!hit || hit->normal.y < minNormalY) return Support::checkContacts;
    auto supported = feet;
    supported.y = standingHeight(*hit);
    // Skin on a platform can make a 30 cm step onto terrain look 2 mm taller.
    // At a ledge test one radius down. That brings the widest part of the
    // rounded foot level with the lip, even above a very distant floor.
    if (startY - supported.y > zombieStepHeight + skin + tolerance) {
        supported.y = startY - radius;
        feet.y = startY;
        return clear(supported, world, skin, contacts, doorContact, collidePlayers)
            ? Support::drop : Support::checkContacts;
    }
    // Keep rounded-foot edge support until the entire capsule can descend.
    // Dropping to the ground under its center too early reenters the ledge.
    const bool descending=supported.y<feet.y;
    if (descending && !clear(supported,world,skin,contacts,doorContact,collidePlayers)) return Support::checkContacts;
    feet=supported;
    // The identical padded contact query has already proved these feet clear.
    // No world/prop/crowd mutation occurs before resolve consumes this result.
    return descending ? Support::clearDescent : Support::checkContacts;
}

struct Footing {
    glm::vec3 feet;
    bool overDrop = false;
};

Footing resolve(glm::vec3 start, glm::vec3 desired, const CollisionWorld& world, WalkingGroundCache* cache,
                ContactCandidates* contacts,std::optional<glm::vec3>* doorContact,bool collidePlayers) {
    auto feet = desired;
    const float allowance = horizontalDistance(start, desired);
    for (int iteration = 0; iteration < resolutionIterations; ++iteration) {
        const auto footing = support(feet,world,start.y,cache,contacts,doorContact,collidePlayers);
        if (footing == Support::clearDescent) return {feet};
        const auto deepest=blockingContact(feet,world,skin,false,contacts,doorContact,collidePlayers);
        if (!deepest) return {feet, footing == Support::drop};
        if (!separateHorizontally(feet, *deepest)) return {start};
        const float correctedTravel = horizontalDistance(start, feet);
        if (correctedTravel > allowance + tolerance) {
            // A glancing jamb correction can slightly exceed the requested
            // length. Shorten it and recheck contacts instead of discarding
            // every subsequent step at the same otherwise passable corner.
            const float scale = allowance / correctedTravel;
            feet.x = start.x + (feet.x - start.x) * scale;
            feet.z = start.z + (feet.z - start.z) * scale;
        }
    }
    const auto footing = support(feet, world, start.y, cache,contacts,doorContact,collidePlayers);
    if (!clear(feet, world,0,contacts,doorContact,collidePlayers)) return {start};
    return {feet, footing == Support::drop};
}
}

std::optional<glm::vec3> zombieStandingFeet(glm::vec3 above, const CollisionWorld& world) {
    const auto feet = standingSupport(above, world);
    if (!feet || !clear(*feet, world, skin)) return {};
    return feet;
}

std::optional<glm::vec3> zombieRecoveryFeet(glm::vec3 pelvis, const CollisionWorld& world) {
    auto feet = standingSupport(pelvis, world);
    if (!feet) return {};
    const float floorY = feet->y;
    for (int attempt = 0; !clear(*feet, world, skin); ++attempt) {
        if (attempt == resolutionIterations) return {};
        // Only scene contacts can shift the target. A player can veto it,
        // but cannot push a recovering zombie to a different position.
        const auto obstacle = blockingContact(*feet, world, skin, false, nullptr, nullptr, false);
        if (!obstacle || std::abs(obstacle->normal.y) >= minNormalY) return {};
        // Leave room for a panel to move slightly during the rise. Elsewhere
        // a skin keeps world-space rounding from recreating the overlap.
        const float margin = obstacle->door ? zombieDoorPadding : skin;
        if (!separateHorizontally(*feet, *obstacle, margin) || horizontalDistance(pelvis, *feet) > radius)
            return {};
        feet = standingSupport({feet->x, pelvis.y, feet->z}, world);
        if (!feet || std::abs(feet->y - floorY) > zombieStepHeight) return {};
    }
    return feet;
}

float zombieWaterSpeed(glm::vec3 feet, const CollisionWorld& world, glm::vec2 heading) {
    const auto sample = world.water().surface(feet.x,feet.z);
    if (!sample) return 1;
    const float immersed = std::clamp(sample->immersion(feet.y)/height,0.f,1.f);
    return 1 - immersed*(.67f - .24f*glm::dot(heading,sample->current));
}

bool zombieHasPassingClearance(glm::vec3 feet, const CollisionWorld& world) {
    if (world.empty()) return true;
    struct Space { glm::vec3 feet; bool clear = true; } space{feet};
    // Leave two steering neighborhoods clear before spreading; otherwise the
    // back of a queue can fan out while its front is already entering a door.
    world.visitContacts(feet, radius, height, 3.f, wallClearance,
        {&space, [](void* context, const Contact& contact) {
            auto& space = *static_cast<Space*>(context);
            // With wide padding, a nearby floor triangle's edge can report a
            // sideways normal even though its surface is beneath the feet.
            if (contact.terrainSupport || contact.point.y <= space.feet.y + tolerance) return true;
            // Padding also reaches above/below the body. Only nearby sides
            // within its standing height constrain horizontal passing space.
            if (contact.depth > tolerance && std::abs(contact.normal.y) < minNormalY &&
                contact.point.y >= space.feet.y && contact.point.y <= space.feet.y + height) {
                space.clear = false;
                return false;
            }
            return true;
        }},nullptr,ContactPolicy::zombieEnvironment);
    return space.clear;
}

ZombieMovement moveZombieBody(glm::vec3 start, glm::vec3 desired, const CollisionWorld& world,
                              ZombieCrowd* crowd, std::size_t id, WalkingGroundCache* groundCache,
                              ContactCandidates* contactCache, std::size_t* sharedCrowdChecks,bool collidePlayers) {
    zombie_profile::Timer timer(zombie_profile::Stage::bodyMovement);
    for (int axis = 0; axis < 3; ++axis)
        if (!std::isfinite(start[axis]) || !std::isfinite(desired[axis])) return {start};
    std::size_t localCrowdChecks = 0;
    auto& crowdChecks = sharedCrowdChecks ? *sharedCrowdChecks : localCrowdChecks;
    if (world.empty()) {
        const auto feet = crowd ? crowd->constrainFrom(id, start, desired, crowdChecks) : desired;
        return {feet, horizontalDistance(start, feet)};
    }
    const glm::vec2 offset(desired.x - start.x, desired.z - start.z);
    const float length = glm::length(offset);
    ZombieMovement result{start};
    if (!std::isfinite(length) || length < 1e-5f) return result;
    const auto direction = offset / length;
    // Huge external timesteps stop after the budget; ordinary app steps need
    // only one or two segments. Never enlarge segments to consume excess time.
    float remaining = std::min(length, maxSegments * maxSegment);
    for (int segment = 0; segment < maxSegments && remaining > 1e-5f; ++segment) {
        const float step = std::min(remaining, maxSegment);
        auto proposed = result.feet + glm::vec3(direction.x * step, 0, direction.y * step);
        auto [accepted, overDrop] = resolve(result.feet, proposed, world, groundCache,contactCache,&result.doorContact,collidePlayers);
        if (horizontalDistance(accepted, proposed) > tolerance) {
            const CharacterStepConfig config{radius, height, zombieStepHeight, minNormalY, skin, wallClearance,
                collidePlayers ? ContactPolicy::zombie : ContactPolicy::zombieEnvironment};
            if (const auto stepped = tryCharacterStep(result.feet, proposed, world, config)) {
                const auto progress = [&](glm::vec3 feet) {
                    return glm::dot(glm::vec2(feet.x - result.feet.x, feet.z - result.feet.z), direction);
                };
                if (progress(stepped->feet) > progress(accepted) + 1e-6f) {
                    accepted = stepped->feet;
                    overDrop = false;
                }
            }
        }
        if (crowd) {
            const auto sceneAccepted = accepted;
            accepted = crowd->constrainFrom(id, result.feet, accepted, crowdChecks);
            if (accepted.x != sceneAccepted.x || accepted.z != sceneAccepted.z) {
                if (accepted.x == result.feet.x && accepted.z == result.feet.z) accepted.y = result.feet.y;
                else overDrop = support(accepted, world, result.feet.y, groundCache,contactCache,
                                        &result.doorContact,collidePlayers) == Support::drop;
                // A crowd slide can change the scene-resolved direction. Reject
                // it if it enters a wall; another correction could reenter the
                // crowd. Unchanged candidates already passed the scene check.
                if (!clear(accepted, world,0,contactCache,&result.doorContact,collidePlayers)) break;
            }
        }
        const float travel = horizontalDistance(result.feet, accepted);
        if (travel < 1e-5f) break;
        result.feet = accepted;
        result.travel += travel;
        result.overDrop = overDrop;
        remaining -= step;
    }
    return result;
}

glm::vec3 advanceZombieFall(glm::vec3 feet, glm::vec3& velocity, float seconds,
                            const CollisionWorld& world, ZombieCrowd* crowd, std::size_t id) {
    zombie_profile::Timer timer(zombie_profile::Stage::bodyMovement);
    constexpr float gravity = 9.81f, terminalSpeed = 50.f;
    const auto land = [&] {
        velocity = glm::vec3(0);
        return feet;
    };
    // Sample the current column every tick. A moving prop, another storey
    // or a slope can change the landing height after takeoff.
    const auto ground = world.walkingGroundAt(feet.x, feet.z, std::numeric_limits<float>::lowest(), feet.y + skin);
    if (!ground) return land(); // Outside the map, retain the last known height.
    const float floor = ground->normal.y >= minNormalY ? standingHeight(*ground) : ground->height;
    const float nextSpeed = std::max(-terminalSpeed, velocity.y - gravity * seconds);
    const float drop = -.5f * (velocity.y + nextSpeed) * seconds;
    velocity.y = nextSpeed;
    const float endY = std::max(floor, feet.y - drop);
    // Short vertical segments also catch the rim of a prop beside the feet
    // which a centre-line support query alone would miss.
    for (int i = 0; i < maxSegments && feet.y > endY; ++i) {
        auto next = feet;
        next.y = std::max(endY, feet.y - maxSegment);
        if (!clear(next, world, skin)) {
            while (feet.y - next.y > tolerance) {
                const auto mid = (feet + next) * .5f;
                if (mid.y == feet.y || mid.y == next.y) break;
                if (clear(mid, world, skin)) feet = mid;
                else next = mid;
            }
            return land();
        }
        feet = next;
    }
    // Grounded locomotion owns the horizontal step on the landing tick.
    if (feet.y <= floor) return land();

    const glm::vec3 displacement(velocity.x * seconds, 0, velocity.z * seconds);
    const auto moved = moveZombieInAir(feet, displacement, world, crowd, id);
    if (horizontalDistance(moved, feet + displacement) > tolerance) velocity.x = velocity.z = 0;
    return moved;
}

glm::vec3 moveZombieInAir(glm::vec3 feet, glm::vec3 displacement, const CollisionWorld& world,
                          ZombieCrowd* crowd, std::size_t id) {
    displacement.y = 0;
    const float length = glm::length(displacement);
    std::size_t checks = 0;
    float remaining = length;
    for (int i = 0; i < maxSegments && remaining > tolerance; ++i) {
        const float distance = std::min(maxSegment, remaining);
        const auto desired = feet + displacement * (distance / length);
        const auto next = crowd ? crowd->constrainFrom(id, feet, desired, checks) : desired;
        if (!clear(next, world, skin)) break;
        feet = next;
        if (next != desired) break;
        remaining -= distance;
    }
    return feet;
}
} // namespace viewer
