#include "zombie_vehicle_attack.hpp"
#include "vehicle_layer.hpp"
#include "zombie_behavior.hpp"
#include "zombie_crowd.hpp"
#include "zombie_melee_attack.hpp"
#include "zombie_layer_physics.hpp"
#include <box3d/box3d.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {
namespace {
using Part = VehiclePart;
using glm::vec3;

glm::vec2 xz(vec3 p) { return {p.x,p.z}; }

// The front of a cab-over truck is reachable. Most windscreens behind a
// bonnet and the rear of a truck cab behind its bed are not.
constexpr float stanceOffset = ZombieCrowd::bodyRadius + .09f;
constexpr float approachRange = 5.f;

void chooseWindow(ZombieBehavior& b, vec3 feet, const VehicleLayer& cars, std::size_t car,
                  const CollisionWorld& world, const ZombieBehaviorPool& neighbors, double now) {
    auto& plan = b.vehicle;
    const auto pose = cars.pose(car).chassis;
    const auto& config = cars.config(car);
    const auto& layout = cars.panelLayout(car);
    const float side = config.bodyWidth.value_or(config.dimensions.x)*.5f + stanceOffset;
    const float end = config.dimensions.z*.5f + stanceOffset;
    const auto local = glm::conjugate(pose.rotation)*(feet-pose.center);
    const auto toWorld = [&](vec3 p) { return pose.center + pose.rotation*p; };
    std::array<unsigned,partIndex(Part::None)> claims{};
    std::vector<std::size_t> nearby;
    neighbors.query(pose.center, approachRange+end, nearby);
    for (auto id : nearby) {
        if (id == b.zombie) continue;
        const auto& other = neighbors.find(id)->vehicle;
        if (other.car == car && other.window != Part::None && other.reviewAt+3. > now)
            ++claims[partIndex(other.window)];
    }

    ZombieVehicleApproach best;
    best.car = car;
    best.reviewAt = now + .4;
    float bestCost = std::numeric_limits<float>::infinity();
    for (const auto& area : layout.areas) {
        if (!vehicleGlass(area.part)) break;
        // Aim at the opening, irrespective of how much glass remains.
        // The middle gives both alternating hands room between pillars.
        const auto pane = area.point(.5f,.5f);
        const auto aim = toWorld(pane);
        const float height = aim.y-feet.y;
        if (height < .65f || height > 1.85f) continue;
        const bool lateral = vehicleSlider(area.part);
        vec3 outside = pane;
        // A swipe rises before descending. Stand back slightly at low
        // windows so it meets the glass on the way down, below the roof.
        const float spacing = std::clamp(1.80f-height,stanceOffset,.77f);
        if (lateral) outside.x = std::copysign(std::max(side,std::abs(pane.x)+spacing),pane.x);
        else outside.z = area.part >= Part::BackLeft ? end : -end;
        if (glm::distance(pane,outside) > maximumZombieDoorReach) continue;
        auto stance = toWorld(outside);
        stance.y = feet.y;
        // Favour the occupant's side, but let a clear approach beat waiting
        // behind another attacker. Keep a planted attacker on its window.
        const float distance = glm::distance(xz(stance),xz(feet));
        float cost = distance + glm::distance(xz(aim),xz(b.target));
        if (distance > ZombieCrowd::bodyRadius) cost += 2.f*claims[partIndex(area.part)];
        if (lateral && local.x*outside.x < 0) cost += 1.f;
        if (area.part == plan.window && plan.car == car)
            cost -= atZombieWindow(plan,feet) ? 4.f : .65f;
        if (cost >= bestCost) continue;
        // A door or wall can obstruct the ideal stance even when the
        // zombie already has room to swing from where it stands.
        const ZombieVehicleApproach candidate{car,area.part,stance,aim,best.reviewAt};
        const auto origin = atZombieWindow(candidate,feet) ? feet : stance;
        const auto contacts = world.contacts(origin, ZombieCrowd::bodyRadius, ZombieCrowd::bodyHeight);
        if (std::any_of(contacts.begin(),contacts.end(),[](const auto& c) {
                return c.depth > .015f && c.normal.y < .6f;
            }) || !world.lineOfSight(origin + vec3(0,1.3f,0),aim)) continue;
        bestCost = cost;
        best = candidate;
    }
    plan = best;
}
} // namespace

void ZombieLayer::checkWindowStrike(ZombieBehavior& b, VehicleLayer& cars) {
    auto& cycle = b.lunge;
    if (cycle.phase != ZombieLunge::Phase::striking || cycle.strikeStopped) return;
    const auto& z = instances[b.zombie];
    const auto part = z.attackClip == 1 ? RagdollPart::lowerArmLeft : RagdollPart::lowerArmRight;
    const auto arm = physics_->world.bodyId(z.ragdollHandle, part);
    std::vector<b3ContactData> contacts(b3Body_GetContactCapacity(arm));
    const int count = b3Body_GetContactData(arm, contacts.data(), int(contacts.size()));
    for (int i = 0; i < count; ++i) {
        const auto& contact = contacts[i];
        const bool armFirst = B3_ID_EQUALS(b3Shape_GetBody(contact.shapeIdA),arm);
        const auto shape = armFirst ? contact.shapeIdB : contact.shapeIdA;
        // Only the chassis hulls carry a car pointer. Wheel contacts are
        // in a different local frame and cannot count as hits on glass.
        if (!b3Shape_GetUserData(shape)) continue;
        const auto body = b3Shape_GetBody(shape);
        const auto car = cars.carForBody(body);
        if (!car) continue;
        const auto center = b3Body_GetWorldCenter(body);
        for (int m = 0; m < contact.manifoldCount; ++m) {
            const auto& surface = contact.manifolds[m];
            const auto n = b3Body_GetLocalVector(body,surface.normal);
            for (int p = 0; p < surface.pointCount; ++p) {
                const auto& hit = surface.points[p];
                if (hit.totalNormalImpulse <= 0) continue;
                const auto point = b3OffsetPos(center,armFirst ? hit.anchorB : hit.anchorA);
                const auto q = b3Body_GetLocalPoint(body,point);
                const auto pane = cars.panelLayout(*car).glassAt({q.x,q.y,q.z},{n.x,n.y,n.z},cars.panels(*car));
                if (!vehicleGlass(pane) || cars.panels(*car).brokenPane(pane)) continue;
                cars.strikePane(*car,pane);
                cycle.strikeStopped = true;
                return;
            }
        }
    }
}

bool atZombieWindow(const ZombieVehicleApproach& plan, vec3 feet) {
    return plan.window != Part::None && glm::distance(xz(feet),xz(plan.stance)) <= .22f &&
           glm::distance(xz(feet),xz(plan.aim)) <=
               std::min(maximumZombieDoorReach,glm::distance(xz(plan.aim),xz(plan.stance))+.12f);
}

std::optional<vec3> zombieWindowDestination(ZombieBehavior& b, vec3 feet, const ZombiePlayer& player,
    const CollisionWorld& world, const ZombieBehaviorPool& neighbors, double now) {
    auto& plan = b.vehicle;
    const auto* cars = world.vehicles();
    // Same stopped-speed threshold as boarding. Exit and motion release
    // the approach immediately, even between scheduled observations.
    if (!player.cabinCar || !cars || *player.cabinCar >= cars->count() || b.targetPlayer != player.id ||
        (b.state != ZombieState::chasing && b.state != ZombieState::investigating) ||
        glm::distance(feet,b.target) > approachRange || now-b.targetObservedSeconds >= 3. ||
        glm::length(cars->pointVelocity(*player.cabinCar,b.target)) >= .65f) {
        plan = {};
        return {};
    }
    if (plan.car != *player.cabinCar) plan = {};
    if (b.sight != ZombieSight::none && now >= plan.reviewAt)
        chooseWindow(b,feet,*cars,*player.cabinCar,world,neighbors,now);
    if (plan.window == Part::None) return {};

    // Round the nearest end instead of steering into the side of the car.
    const auto pose = cars->pose(plan.car).chassis;
    const auto& c = cars->config(plan.car);
    const float x = .5f*c.bodyWidth.value_or(c.dimensions.x) + stanceOffset;
    const float z = .5f*c.dimensions.z + stanceOffset;
    const auto inverse = glm::conjugate(pose.rotation);
    const auto here = inverse*(feet-pose.center), goal = inverse*(plan.stance-pose.center);
    vec3 corner = here;
    if (vehicleSlider(plan.window) && here.x*glm::sign(goal.x) < x-.12f) {
        corner.x = std::copysign(x,goal.x);
        corner.z = std::copysign(z,here.x*goal.x < 0 ? here.z : here.z+goal.z);
        if (std::abs(here.z) < z-.1f && here.x*goal.x < 0) corner.x = -corner.x;
    } else if (!vehicleSlider(plan.window) && here.z*glm::sign(goal.z) < z-.12f) {
        corner.z = std::copysign(z,goal.z);
        corner.x = std::copysign(x,here.z*goal.z < 0 ? here.x : here.x+goal.x);
        if (std::abs(here.x) < x-.1f && here.z*goal.z < 0) corner.z = -corner.z;
    } else return plan.stance;
    return pose.center + pose.rotation*corner;
}
} // namespace viewer
