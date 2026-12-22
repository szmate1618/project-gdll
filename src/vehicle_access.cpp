#include "vehicle_access.hpp"
#include "vehicle_player.hpp"
#include "door_interaction.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
namespace {
using Part = VehiclePart;
using glm::vec3;
constexpr float stoppedSpeed = .65f;
constexpr float intentSeconds = .22f;
constexpr float minOpeningAlignment = .72f;
constexpr unsigned openTravel = 190; // About 54 degrees on a side door.
struct Opening {
    vec3 sill, outward;
    float width, ceiling;
};

Opening opening(const VehiclePanelLayout& layout, Part part) {
    // First metal patch is the lower leaf. Use its belt-line span, including
    // the space above a tapered wheel arch. The hinge end stays obstructed.
    const auto& hinge = layout.hinges.at(partIndex(part));
    for (const auto& a : layout.areas) if (a.part == part) {
        if (part == Part::Trunk)
            return {a.point(.5f,1), {0,0,-hinge.axis.x}, a.across.x, hinge.pivot.y};
        return {a.point(.68f,1), {hinge.axis.y,0,0}, a.across.z*a.right, 0};
    }
    throw std::out_of_range("Vehicle has no such opening");
}
vec3 worldPoint(const BoxPose& box, vec3 point) { return box.center + box.rotation*point; }
vec3 forward(float degrees) {
    const auto a = glm::radians(degrees);
    return {std::cos(a),0,std::sin(a)};
}
std::optional<float> movementYawDegrees(const FPSInput& input) {
    if (std::hypot(input.forward,input.right) < .5f) return {};
    return input.yawDegrees + glm::degrees(std::atan2(input.right,input.forward));
}
bool stopped(const VehicleLayer& cars, std::size_t car) {
    return glm::length(cars.velocity(car)) < stoppedSpeed &&
           (cars.pose(car).chassis.rotation*vec3(0,1,0)).y > .75f;
}

vec3 threshold(const VehicleLayer& cars, VehicleSeatRef place) {
    const auto& layout = cars.panelLayout(place.car);
    const auto door = opening(layout,vehicleOpening(layout,place.seat));
    auto point = door.sill;
    // Duck under the door frame or lift over the lip of a boot.
    point.y += place.seat == vehicleTrunk ? .045f : .12f;
    return worldPoint(cars.pose(place.car).chassis,point);
}
vec3 pathEye(vec3 outside, vec3 through, vec3 inside, float t) {
    const float s = glm::smoothstep(0.f,1.f,t);
    // Keep the middle of the turn at the opening. The outside leg ducks
    // before crossing the sill, then the inside leg turns towards the seat.
    vec3 p = s < .5f ? glm::mix(outside,through,2*s) : glm::mix(through,inside,2*s-1);
    if (s < .5f && outside.y > through.y) {
        p = glm::mix(outside,through,glm::smoothstep(.10f,.5f,s));
        p.y = glm::mix(outside.y,through.y,glm::smoothstep(0.f,.29f,s));
    }
    if (s >= .5f && inside.y < through.y) {
        p = glm::mix(through,inside,glm::smoothstep(.62f,1.f,s));
        p.y = glm::mix(through.y,inside.y,glm::smoothstep(.5f,.78f,s));
    }
    return p;
}
bool clearAt(const VehicleLayer& cars, std::size_t car, const CollisionWorld& world, vec3 eye) {
    // The tucked head/shoulders clear the frame. Only the selected car's
    // solid core is hollow here. All swung-out leaves and other cars remain.
    const auto base = eye - vec3(0,.54f,0);
    auto contacts = world.contacts(base,.20f,.66f,0,0,ContactPolicy::seatedLean);
    cars.appendContacts(base,.20f,.66f,0,contacts,car);
    return std::none_of(contacts.begin(),contacts.end(),[](const auto& c){ return c.depth > .005f; });
}
bool clearRoute(const VehicleLayer& cars, VehicleSeatRef place, const CollisionWorld& world, vec3 outside) {
    const auto through = threshold(cars,place);
    const auto inside = vehicleSeat(cars,place.car,place.seat);
    if (!world.lineOfSight(outside,through) || !world.lineOfSight(through,inside)) return false;
    for (int i=0; i<=16; ++i)
        if (!clearAt(cars,place.car,world,pathEye(outside,through,inside,i/16.f))) return false;
    return true;
}
std::optional<FPSState> landing(const CollisionWorld& world, const FPSController& player, vec3 point,
                                 float yaw, bool jump) {
    const auto& config = player.config();
    const auto ground = world.groundAt(point.x,point.z,point.y-1.6f,point.y+.55f);
    if (!ground || ground->normal.y < .707f) return {};
    // Match the walking capsule's tangent point on a slope.
    const float rise = (config.radius+config.skin)/ground->normal.y - config.radius;
    const vec3 feet(point.x,ground->height+rise,point.z);
    if (world.water().immersion(feet) >= .67f*config.height ||
        world.insideBuilding(feet,config.radius,config.height)) return {};
    for (const auto& c : world.contacts(feet,config.radius,config.height,0,0,ContactPolicy::player))
        if (c.depth > .002f) return {};
    // Never use a spawn search here. A blocked landing must not move us
    // through a wall, onto the roof or to the other side of the car.
    const auto previous = player.movementState();
    FPSState state;
    state.feet = feet;
    state.grounded = true;
    state.groundNormal = ground->normal;
    state.jumpHeld = jump;
    state.bodyYawDegrees = yaw;
    state.exertion = previous.exertion;
    state.injuryMovement = previous.injuryMovement;
    state.attributes = previous.attributes;
    state.equipmentMassKg = previous.equipmentMassKg;
    state.water = previous.water;
    state.water.swimming = false;
    return state;
}
}

VehiclePart vehicleOpening(const VehiclePanelLayout& layout, std::size_t seat) {
    if (seat == vehicleTrunk) return Part::Trunk;
    if (seat >= maxVehicleSeats) throw std::out_of_range("Invalid vehicle seat");
    return Part(layout.hinges[seat].radians ? seat : seat%2);
}
bool vehicleOpeningClear(const VehicleLayer& cars, VehicleSeatRef place) {
    const auto part = vehicleOpening(cars.panelLayout(place.car),place.seat);
    return cars.panels(place.car).travel[partIndex(part)] >= openTravel;
}
glm::vec3 vehicleSeat(const VehicleLayer& cars, std::size_t car, std::size_t seat) {
    const auto box = cars.pose(car).chassis;
    if (seat != vehicleTrunk) return worldPoint(box,cars.config(car).seats.at(seat).eyePosition);
    const auto lid = opening(cars.panelLayout(car),Part::Trunk);
    auto eye = lid.sill - lid.outward*.43f;
    eye.y = lid.ceiling >= .78f ? .65f : std::min(.09f,lid.ceiling-.14f);
    return worldPoint(box,eye);
}

std::optional<VehicleSeatRef> vehicleApproach(const VehicleLayer& cars, vec3 eye, float yawDegrees,
                                             bool rear, const VehicleAvailability& available) {
    std::optional<VehicleSeatRef> best;
    float nearest = 2.f;
    for (const auto car : cars.panelCandidates(eye,eye,1.8f)) {
        const auto& layout = cars.panelLayout(car);
        if (layout.areas.empty() || !stopped(cars,car)) continue;
        const auto box = cars.pose(car).chassis;
        const auto inv = glm::conjugate(box.rotation);
        const auto facing = inv * forward(yawDegrees);
        for (unsigned i=0; i<layout.hinges.size(); ++i) {
            if (!layout.hinges[i].radians) continue;
            const auto part = Part(i);
            const auto door = opening(layout,part);
            const auto diff = inv*(eye-box.center)-door.sill;
            const float distance = glm::dot(diff,door.outward);
            const float inward = -glm::dot(facing,door.outward);
            if (distance < .12f || distance > .88f || inward < minOpeningAlignment || std::abs(diff.y) > 1.15f) continue;
            // Where would this movement cross the plane of the closed leaf?
            const auto intercept = diff + facing * (distance/inward);
            const float side = part == Part::Trunk ? intercept.x : intercept.z;
            const float half = .5f*door.width;
            const float center = part == Part::Trunk ? 0 : -.18f*door.width;
            if (std::abs(side-center) > half-.055f) continue;
            const auto& seats = cars.config(car).seats;
            const auto seat = part == Part::Trunk ? vehicleTrunk :
                rear && i<2 && i+2<seats.size() && !layout.hinges[i+2].radians ? i+2 : i;
            if (seat != vehicleTrunk && seat >= seats.size()) continue;
            const float score = distance + std::abs(side);
            if (score < nearest) {
                nearest = score;
                best = VehicleSeatRef{car,seat};
            }
        }
    }
    // Never silently fall through to a different door or the seat across
    // the cabin when the intended place is occupied.
    if (best && available && !available(best->car,best->seat)) return {};
    return best;
}
std::string vehicleEntryLabel(const VehicleLayer& cars, const VehicleSeatRef& entry) {
    const bool trunk = entry.seat == vehicleTrunk;
    if (!vehicleOpeningClear(cars,entry))
        return trunk ? "Alt + left-drag up to lift lid" : "Alt + left-drag down to open door";
    const auto& layout = cars.panelLayout(entry.car);
    const bool twoDoor = !trunk && entry.seat<2 && cars.config(entry.car).seats.size()>entry.seat+2 &&
                         !layout.hinges[entry.seat+2].radians;
    if (trunk) return "Walk into the trunk";
    return std::string("Walk in for the ") + vehicleSeatName(entry.seat) + " seat" +
        (twoDoor ? " / Hold Ctrl for rear seat" : "");
}

std::optional<VehicleSeatRef> VehicleAccess::board(float dt, const VehicleLayer& cars, const CollisionWorld& world,
        const FPSController& player, const FPSInput& input, const VehicleAvailability& available) {
    const auto previous = target_;
    target_.reset();
    if (!player.grounded() || player.stance()==PlayerStance::Prone || player.movementState().vault ||
        player.water().swimming || input.jump) return {};
    const auto direction = movementYawDegrees(input);
    if (!direction) return {};
    const auto outside = player.eyePosition();
    const auto place = vehicleApproach(cars,outside,*direction,input.crouch,available);
    if (!place || !vehicleOpeningClear(cars,*place)) return {};
    const auto box = cars.pose(place->car).chassis;
    const auto local = glm::conjugate(box.rotation)*(player.feet()-box.center);
    if (std::abs(local.y+vehiclePivotHeight) > .55f) return {};
    // Sustained inward input still counts when the collision solver has
    // stopped the player's feet at the sill. Reset on a glance or reversal.
    if (!previous || previous->car!=place->car || previous->seat!=place->seat) intentSeconds_ = 0;
    target_ = place;
    intentSeconds_ += std::min(dt,.1f);
    if (intentSeconds_ < intentSeconds) return {};
    intentSeconds_ = 0;
    if (!clearRoute(cars,*place,world,outside)) return {};
    climb = VehicleClimb{outside,0,false};
    release_ = true;
    return place;
}
bool VehicleAccess::toggleDriving(VehicleLayer& cars, VehicleSeatRef place) {
    if (place.seat != 0 || climb) return false;
    driving = !driving;
    cars.setDriven(place.car,driving);
    release_ = true;
    intentSeconds_ = 0;
    return true;
}
glm::vec3 VehicleAccess::eye(const VehicleLayer& cars, VehicleSeatRef place) const {
    const auto inside = vehicleSeat(cars,place.car,place.seat);
    if (!climb) return inside;
    return pathEye(climb->outsideEye,threshold(cars,place),inside,
                   climb->exiting ? 1-climb->progress : climb->progress);
}
PlayerStance VehicleAccess::stance(const VehicleLayer& cars, VehicleSeatRef place) const {
    if (climb) return PlayerStance::Crouched;
    if (place.seat != vehicleTrunk) return PlayerStance::Standing;
    return opening(cars.panelLayout(place.car),Part::Trunk).ceiling >= .78f ?
        PlayerStance::Crouched : PlayerStance::Prone;
}
FPSState VehicleAccess::movement(const VehicleLayer& cars, VehicleSeatRef place,
                                 const FPSController& player, float yaw) const {
    const auto previous = player.movementState();
    FPSState state;
    state.exertion = previous.exertion;
    state.water = previous.water;
    state.water.swimming = false;
    state.accumulator = previous.accumulator;
    state.attributes = previous.attributes;
    state.injuryMovement = previous.injuryMovement;
    state.equipmentMassKg = previous.equipmentMassKg;
    state.bodyYawDegrees = yaw;
    state.stance = state.takeoffStance = stance(cars,place);
    state.posture = static_cast<float>(state.stance);
    state.lean = state.stance == PlayerStance::Standing ? previous.lean : 0;
    state.grounded = state.stance != PlayerStance::Standing;
    const auto& config = player.config();
    const float height = state.stance == PlayerStance::Prone ? config.proneEyeHeight :
        state.stance == PlayerStance::Crouched ? config.crouchHeight-config.height+config.eyeHeight : config.eyeHeight;
    state.feet = eye(cars,place) - vec3(0,height,0);
    return state;
}
std::optional<FPSState> VehicleAccess::update(float dt, VehicleLayer& cars, VehicleSeatRef place,
        const CollisionWorld& world, const FPSController& player, const FPSInput& input) {
    if (input.forward == 0 && input.right == 0) release_ = false;
    const auto car = place.car;
    if (!climb && input.crouch && input.jump) {
        const auto exit = vehicleExitState(cars,car,place.seat,world,player);
        if (exit && exit->water.swimming) return exit;
    }
    const auto& layout = cars.panelLayout(car);
    if (driving || layout.areas.empty()) return {};
    const bool parked = stopped(cars,car);
    if (climb) {
        const bool leaving = climb->exiting;
        const auto outside = climb->outsideEye;
        const float t0 = climb->progress;
        climb->progress = std::min(1.f,t0 + dt/VehicleClimb::seconds);
        const bool blocked = !parked || !vehicleOpeningClear(cars,place) || !clearAt(cars,car,world,eye(cars,place));
        if (!blocked && climb->progress < 1.f) return {};
        climb.reset();
        // An interrupted entry returns outside until the sill is crossed.
        // On exit we keep the seat until the landing is checked a second time.
        if ((leaving && !blocked) || (!leaving && blocked && t0 < .5f)) {
            const auto point = outside - vec3(0,player.config().eyeHeight,0);
            return landing(world,player,point,input.yawDegrees,input.jump);
        }
        return {};
    }
    if (release_) return {};
    const auto part = vehicleOpening(layout,place.seat);
    if (input.crouch && input.forward != 0 && parked) {
        // Keep sub-byte travel at high frame rates.
        const auto index = partIndex(part);
        panelFraction_ += dt * input.forward * 360.f;
        const int steps = int(panelFraction_);
        panelFraction_ -= steps;
        const int travel = std::clamp(int(cars.panels(car).travel[index])+steps,0,255);
        tryMoveVehiclePanel(cars,world,car,part,static_cast<std::uint8_t>(travel));
        intentSeconds_ = 0;
        return {};
    }
    const auto box = cars.pose(car).chassis;
    const auto door = opening(layout,part);
    const auto direction = movementYawDegrees(input);
    if (!direction || !parked || !vehicleOpeningClear(cars,place) ||
        glm::dot(forward(*direction),box.rotation*door.outward) < minOpeningAlignment) {
        intentSeconds_ = 0;
        return {};
    }
    intentSeconds_ += std::min(dt,.1f);
    if (intentSeconds_ < intentSeconds) return {};
    intentSeconds_ = 0;
    for (float distance : {.76f,.58f,1.f}) {
        auto local = door.sill + distance*door.outward;
        local.y = -vehiclePivotHeight;
        const auto exit = landing(world,player,worldPoint(box,local),input.yawDegrees,input.jump);
        if (!exit) continue;
        const auto outside = exit->feet + vec3(0,player.config().eyeHeight,0);
        if (!clearRoute(cars,place,world,outside)) continue;
        climb = VehicleClimb{outside,0,true};
        break;
    }
    return {};
}
} // namespace viewer
