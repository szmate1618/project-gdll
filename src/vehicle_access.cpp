#include "vehicle_access.hpp"
#include "vehicle_player.hpp"
#include "player_fall_pose.hpp"
#include "vehicle_escape.hpp"
#include "door_interaction.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
glm::vec3 vehicleCabinEye(const VehicleConfig& config, std::size_t seat, float transfer) {
    const auto from = config.seats.at(seat).eyePosition;
    const auto other = oppositeSeat(seat);
    if (transfer <= 0 || other >= config.seats.size()) return from;
    const float t = glm::smoothstep(0.f,1.f,transfer);
    // Duck forward over the console in chassis space, even after a roll.
    return glm::mix(from,config.seats[other].eyePosition,t) + glm::vec3(0,-.12f,-.08f)*(4*t*(1-t));
}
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
bool settled(const VehicleLayer& cars, VehicleSeatRef place) {
    return glm::length(cars.velocity(place.car)) < stoppedSpeed &&
        glm::length(cars.pointVelocity(place.car,vehicleSeat(cars,place.car,place.seat))) < stoppedSpeed;
}
// Walking normally ignores camera pitch. In a rollover the upper opening
// can be directly overhead, so forward/back must follow the vertical aim too.
vec3 cabinDirection(const FPSInput& input, const BoxPose& box) {
    if (std::hypot(input.forward,input.right) < .5f) return {};
    const vec3 up(0,1,0);
    auto ahead = forward(input.yawDegrees);
    const auto right = glm::cross(ahead,up);
    if (std::abs((box.rotation*up).y) < .75f) {
        const auto pitch = glm::radians(input.pitchDegrees);
        ahead = std::cos(pitch)*ahead + std::sin(pitch)*up;
    }
    return glm::conjugate(box.rotation)*glm::normalize(input.forward*ahead + input.right*right);
}

// Keep sub-byte travel at high frame rates. A wall may stop the leaf early
// and still leave a wide enough opening for the normal clearance check.
enum class Travel { moving, ready, blocked };
Travel swingPanel(float dt, float& fraction, VehicleLayer& cars, VehicleSeatRef place,
                  const CollisionWorld& world, Part part, bool close) {
    const auto travel = cars.panels(place.car).travel[partIndex(part)];
    const int target = close ? 0 : 255;
    if (travel == target) return Travel::ready;
    fraction += dt * 360.f;
    const int steps = int(fraction);
    fraction -= steps;
    const int next = std::clamp(travel + (close ? -steps : steps),0,255);
    if (!tryMoveVehiclePanel(cars,world,place.car,part,static_cast<std::uint8_t>(next)))
        return !close && !vehicleSlider(part) && travel >= openTravel ? Travel::ready : Travel::blocked;
    return next == target ? Travel::ready : Travel::moving;
}

bool approachOpening(VehicleUse& use, const VehicleLayer& cars, const FPSController& player, float yaw) {
    const auto place = use.place;
    const auto& layout = cars.panelLayout(place.car);
    const auto door = opening(layout,vehicleOpening(layout,place.seat));
    const auto box = cars.pose(place.car).chassis;
    const auto local = glm::conjugate(box.rotation)*(player.feet()-box.center);
    const auto delta = local-door.sill;
    const float distance = glm::dot(delta,door.outward);
    const float along = place.seat == vehicleTrunk ? delta.x : delta.z+.18f*door.width;
    if (distance < .12f || distance > 1.8f || std::abs(along) > .5f*door.width+.45f ||
        std::abs(local.y+vehiclePivotHeight) > .55f) return false;
    use.walk = {};
    if (place.seat == vehicleTrunk || vehicleOpeningClear(cars,place)) return true;

    // Stand just beyond the arc of the free edge. A player near the hinge
    // also steps toward the handle so the open door won't cut off the route.
    const auto alongHinge = local.z-layout.hinges[partIndex(use.part)].pivot.z;
    const glm::vec2 here(distance,alongHinge);
    glm::vec2 goal(distance,std::max(alongHinge,.68f*door.width));
    const auto radius = door.width+player.bodyRadius()+.08f;
    if (glm::length(goal) < radius) goal = glm::normalize(goal)*radius;
    const auto step = goal-here;
    if (glm::length(step) > .04f) {
        const auto direction = box.rotation*(door.outward*step.x+vec3(0,0,step.y));
        const auto facing = forward(yaw);
        const auto right = glm::cross(facing,vec3(0,1,0));
        use.walk = glm::vec2(glm::dot(facing,direction),glm::dot(right,direction)) *
                   std::min(3.f,.75f/glm::length(step));
    }
    return true;
}

void finishPanel(float dt, VehicleLayer& cars, const CollisionWorld& world, VehicleUse& use) {
    if (cars.panels(use.place.car).brokenPane(use.part) ||
        swingPanel(dt,use.fraction,cars,use.place,world,use.part,use.kind!=VehicleUse::lower) != Travel::moving)
        use = {};
}

bool clearAcross(const VehicleLayer& cars, VehicleSeatRef place, const CollisionWorld& world,
                 const VehicleAvailability& available) {
    const auto other = oppositeSeat(place.seat);
    const auto& config = cars.config(place.car);
    if (other >= config.seats.size() || (available && !available(place.car,other))) return false;
    const auto box = cars.pose(place.car).chassis;
    auto previous = worldPoint(box,vehicleCabinEye(config,place.seat));
    for (int i=1; i<=12; ++i) {
        const auto eye = worldPoint(box,vehicleCabinEye(config,place.seat,i/12.f));
        const auto center = eye-box.rotation*vec3(0,.18f,0);
        if (!world.lineOfSight(previous,eye) ||
            !vehiclePassageClear(cars,place.car,world,center-vec3(0,.16f,0),.16f,.32f)) return false;
        previous = eye;
    }
    return true;
}

vec3 threshold(const VehicleLayer& cars, VehicleSeatRef place) {
    const auto& layout = cars.panelLayout(place.car);
    const auto door = opening(layout,vehicleOpening(layout,place.seat));
    auto point = door.sill;
    // Duck under the door frame or lift over the lip of a boot.
    point.y += place.seat == vehicleTrunk ? .045f : .12f;
    return worldPoint(cars.pose(place.car).chassis,point);
}
// Both the takeoff and its clearance follow the moving car until release.
// +Z is rearward in the chassis. Push outward with a small forward component.
struct Launch {
    vec3 hips, direction;
    float yaw() const { return glm::degrees(std::atan2(direction.z,direction.x)); }
    vec3 eye() const { return playerLaunchPose(hips,yaw()).eye(); }
};
Launch launchPose(const VehicleLayer& cars, VehicleSeatRef place) {
    const auto& layout = cars.panelLayout(place.car);
    const auto door = opening(layout,vehicleOpening(layout,place.seat));
    const auto box = cars.pose(place.car).chassis;
    const auto outward = box.rotation*door.outward;
    const auto ahead = box.rotation*vec3(0,0,-1);
    auto hips = worldPoint(box,door.sill) + .87f*outward - .10f*ahead;
    hips.y += .10f;
    return {hips,glm::normalize(outward+.32f*ahead)};
}
bool launchClear(const VehicleLayer& cars, VehicleSeatRef place, const CollisionWorld& world, const Launch& launch) {
    if (!vehicleOpeningClear(cars,place) || !world.lineOfSight(threshold(cars,place),launch.eye())) return false;
    for (float along : {-.52f,-.26f,0.f,.30f,.60f}) {
        const auto base = launch.hips + along*launch.direction + vec3(0,along*.6f-.25f,0);
        if (!vehiclePassageClear(cars,place.car,world,base,.18f,.54f)) return false;
    }
    return true;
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
    return vehiclePassageClear(cars,car,world,eye-vec3(0,.54f,0),.20f,.66f);
}
bool clearRoute(const VehicleLayer& cars, VehicleSeatRef place, const CollisionWorld& world, vec3 outside) {
    const auto through = threshold(cars,place);
    const auto inside = vehicleSeat(cars,place.car,place.seat);
    if (!world.lineOfSight(outside,through) || !world.lineOfSight(through,inside)) return false;
    for (int i=0; i<=16; ++i)
        if (!clearAt(cars,place.car,world,pathEye(outside,through,inside,i/16.f))) return false;
    return true;
}
}

VehiclePart vehicleOpening(const VehiclePanelLayout& layout, std::size_t seat) {
    if (seat == vehicleTrunk) return Part::Trunk;
    if (seat >= maxVehicleSeats) throw std::out_of_range("Invalid vehicle seat");
    return Part(layout.hinges[seat].radians ? seat : seat%2);
}
bool vehicleJumpSpeed(const VehicleLayer& cars, VehicleSeatRef place) {
    // At speeds the player can run out, keep the existing stopped-car exit.
    const auto v = cars.pointVelocity(place.car,vehicleSeat(cars,place.car,place.seat));
    return std::hypot(v.x,v.z) > FPSConfig{}.runSpeed;
}

PhysicalPlayerPose vehicleJumpPose(const VehicleLayer& cars, VehicleSeatRef place, const VehicleClimb& climb) {
    const auto launch = launchPose(cars,place);
    const auto eye = pathEye(launch.eye(),threshold(cars,place),vehicleSeat(cars,place.car,place.seat),1-climb.progress);
    auto pose = playerLaunchPose(launch.hips,launch.yaw(),climb.progress);
    const auto delta = glm::vec4(eye-pose.eye(),0);
    for (auto& m : pose.parts) m[3] += delta;
    return pose;
}

bool vehicleOpeningClear(const VehicleLayer& cars, VehicleSeatRef place) {
    const auto part = vehicleOpening(cars.panelLayout(place.car),place.seat);
    return cars.panels(place.car).travel[partIndex(part)] >= openTravel;
}
glm::vec3 vehicleSeat(const VehicleLayer& cars, std::size_t car, std::size_t seat) {
    const auto box = cars.pose(car).chassis;
    if (seat != vehicleTrunk) return worldPoint(box,vehicleCabinEye(cars.config(car),seat));
    const auto lid = opening(cars.panelLayout(car),Part::Trunk);
    auto eye = lid.sill - lid.outward*.43f;
    eye.y = lid.ceiling >= .78f ? .65f : std::min(.09f,lid.ceiling-.14f);
    return worldPoint(box,eye);
}

std::optional<VehicleSeatRef> vehiclePlaceForOpening(const VehicleLayer& cars, std::size_t car,
                                                      VehiclePart part, bool rear) {
    if (part > Part::Trunk || !stopped(cars,car)) return {};
    if (part == Part::Trunk) return VehicleSeatRef{car,vehicleTrunk};
    auto seat = partIndex(part);
    const auto count = cars.config(car).seats.size();
    if (seat >= count) return {};
    if (rear && seat < 2 && seat+2 < count && !cars.panelLayout(car).hinges[seat+2].radians) seat += 2;
    return VehicleSeatRef{car,seat};
}

std::optional<VehicleSeatRef> vehicleApproach(const VehicleLayer& cars, vec3 eye, float yawDegrees,
                                             bool rear, const VehicleAvailability& available) {
    std::optional<VehicleSeatRef> best;
    float nearest = 2.f;
    for (const auto car : cars.panelCandidates(eye,eye,1.8f)) {
        const auto& layout = cars.panelLayout(car);
        if (layout.areas.empty()) continue;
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
            const float score = distance + std::abs(side);
            if (score < nearest) {
                const auto place = vehiclePlaceForOpening(cars,car,part,rear);
                if (!place) continue;
                nearest = score;
                best = place;
            }
        }
    }
    // Never silently fall through to a different door or the seat across
    // the cabin when the intended place is occupied.
    if (best && available && !available(best->car,best->seat)) return {};
    return best;
}
std::string vehicleEntryLabel(const VehicleLayer& cars, const VehicleSeatRef& entry, bool aimed) {
    const bool trunk = entry.seat == vehicleTrunk;
    if (!aimed && !vehicleOpeningClear(cars,entry))
        return trunk ? "Aim at the lid and press Enter" : "Aim at the door and press Enter";
    if (trunk) return aimed ? "Enter to climb into trunk" : "Walk into the trunk";
    const auto rear = vehiclePlaceForOpening(cars,entry.car,VehiclePart(entry.seat),true);
    const bool twoDoor = rear && rear->seat != entry.seat;
    return std::string(aimed ? "Enter for the " : "Walk in for the ") + vehicleSeatName(entry.seat) + " seat" +
        (twoDoor ? " / Hold Ctrl for rear seat" : "");
}

std::optional<VehicleSeatRef> VehicleAccess::board(float dt, VehicleLayer& cars, const CollisionWorld& world,
        const FPSController& player, const FPSInput& input, const VehicleAvailability& available, VehicleUse* use) {
    const auto previous = target_;
    target_.reset();
    if (use && use->kind == VehicleUse::close) {
        if (stopped(cars,use->place.car)) finishPanel(dt,cars,world,*use);
        else *use = {};
        return {};
    }
    if (!player.grounded() || player.stance()==PlayerStance::Prone || player.movementState().vault ||
        player.water().swimming || input.jump) {
        if (use) *use = {};
        return {};
    }
    if (use && use->kind == VehicleUse::enter) {
        const auto place = use->place;
        if (!stopped(cars,place.car) || !approachOpening(*use,cars,player,input.yawDegrees) ||
            (available && !available(place.car,place.seat))) {
            *use = {};
            return {};
        }
        if (use->walk != glm::vec2(0)) {
            use->approachSeconds += dt;
            if (use->approachSeconds > 1.5f) { *use = {}; return {}; }
            if (glm::length(use->walk) > .55f) return {};
        }
        const auto result = swingPanel(dt,use->fraction,cars,place,world,use->part,false);
        if (result == Travel::moving) return {};
        const auto eye = player.eyePosition();
        if (result == Travel::blocked || !clearRoute(cars,place,world,eye)) {
            *use = {};
            return {};
        }
        climb = VehicleClimb{eye,0,false};
        release_ = true;
        intentSeconds_ = 0;
        // A trunk stays open for the player who just climbed in.
        use->kind = place.seat == vehicleTrunk ? VehicleUse::none : VehicleUse::close;
        return place;
    }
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
    if (place.seat != 0 || climb || strike) return false;
    driving = !driving;
    cars.setDriven(place.car,driving);
    release_ = true;
    intentSeconds_ = 0;
    return true;
}
bool VehicleAccess::punchWindow(const VehicleLayer& cars, VehicleSeatRef place,
                                const CollisionWorld& world, vec3 aim) {
    if (driving || climb || strike || place.seat == vehicleTrunk) return false;
    const auto origin = vehicleSeat(cars,place.car,place.seat);
    const auto hit = cars.panelHit(origin,aim,VehicleStrike::reach);
    if (!hit || hit->car != place.car || !vehicleGlass(hit->part) ||
        !world.lineOfSight(origin,hit->point)) return false;
    const auto box = cars.pose(place.car).chassis;
    strike = VehicleStrike{glm::conjugate(box.rotation)*(hit->point-box.center),hit->part};
    intentSeconds_ = 0;
    return true;
}
glm::vec3 VehicleAccess::eye(const VehicleLayer& cars, VehicleSeatRef place) const {
    if (!climb) return vehicleSeat(cars,place.car,place.seat);
    if (climb->route == VehicleRoute::across)
        return worldPoint(cars.pose(place.car).chassis,vehicleCabinEye(cars.config(place.car),place.seat,climb->progress));
    if (climb->route == VehicleRoute::bailout)
        return pathEye(launchPose(cars,place).eye(),threshold(cars,place),vehicleSeat(cars,place.car,place.seat),
                       1-climb->progress);
    if (climb->emergency()) return vehicleEscapeEye(cars,place,*climb);
    return pathEye(climb->outsideEye,threshold(cars,place),vehicleSeat(cars,place.car,place.seat),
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
std::optional<FPSState> VehicleAccess::update(float dt, VehicleLayer& cars, VehicleSeatRef& place,
        const CollisionWorld& world, const FPSController& player, const FPSInput& input,
        const VehicleAvailability& available, VehicleUse* use) {
    if (input.forward == 0 && input.right == 0) release_ = false;
    const auto car = place.car;
    if (use && use->toggleDriving) {
        toggleDriving(cars,place);
        release_ = input.forward != 0 || input.right != 0;
        use->toggleDriving = false;
        if (use->kind == VehicleUse::exit || use->kind == VehicleUse::manual) *use = {};
        return {};
    }
    // Keep the immediate deep-water rescue available even at the wheel.
    if (!climb && input.crouch && input.jump) {
        if (auto exit = vehicleSwimExit(cars,car,place.seat,world,player)) {
            if (use) *use = {};
            return exit;
        }
    }
    if (strike) {
        const auto before = strike->progress;
        strike->progress += dt/VehicleStrike::seconds;
        if (before < VehicleStrike::contact && strike->progress >= VehicleStrike::contact) {
            // Recast at contact. A door swung away or a new blocker can
            // spoil the strike, and a miss never transfers to another pane.
            const auto origin = vehicleSeat(cars,car,place.seat);
            const auto target = worldPoint(cars.pose(car).chassis,strike->localHit);
            const auto hit = cars.panelHit(origin,target-origin,VehicleStrike::reach);
            if (hit && hit->car == car && hit->part == strike->pane &&
                glm::distance(hit->point,target) < .05f && world.lineOfSight(origin,hit->point))
                cars.breakPane(car,hit->part);
        }
        if (strike->progress >= 1) strike.reset();
        return {};
    }
    const auto& layout = cars.panelLayout(car);
    if (use && !climb && (use->kind == VehicleUse::close || use->kind == VehicleUse::lower ||
                          use->kind == VehicleUse::raise)) {
        intent_ = Intent::none;
        intentSeconds_ = 0;
        finishPanel(dt,cars,world,*use);
        return {};
    }
    if (driving || layout.areas.empty()) return {};
    if (climb) {
        const bool leaving = climb->exiting;
        const auto outside = climb->outsideEye;
        const float t0 = climb->progress;
        climb->progress = std::min(1.f,t0 + dt/climb->duration());
        if (climb->route == VehicleRoute::bailout) {
            const auto pose = launchPose(cars,place);
            climb->outsideEye = pose.eye();
            if (!use || !launchClear(cars,place,world,pose)) {
                climb.reset();
                return {};
            }
            if (climb->progress < 1.f) return {};
            auto state = movement(cars,place,player,input.yawDegrees);
            const auto velocity = cars.pointVelocity(car,pose.hips)+2.6f*pose.direction+vec3(0,1.1f,0);
            state.feet = pose.hips-vec3(0,.89f,0);
            state.bodyYawDegrees = pose.yaw();
            state.grounded = false;
            state.horizontalVelocity = {velocity.x,velocity.z};
            state.verticalVelocity = velocity.y;
            climb.reset();
            use->kind = VehicleUse::launched;
            return state;
        }
        if (climb->route == VehicleRoute::across) {
            if (settled(cars,place) && clearAcross(cars,place,world,available)) {
                if (climb->progress < 1.f) return {};
                place.seat = oppositeSeat(place.seat);
            }
            climb.reset();
            release_ = true;
            return {};
        }
        if (climb->emergency()) {
            const bool clear = settled(cars,place) && vehicleEscapeClear(cars,place,world,*climb,t0);
            if (clear && climb->progress < 1.f) return {};
            climb.reset();
            if (!clear) return {};
            const auto& cfg = player.config();
            const auto feet = outside-vec3(0,cfg.crouchHeight-(cfg.height-cfg.eyeHeight),0);
            auto exit = vehicleLanding(world,player,feet,input.yawDegrees,input.jump,true);
            if (exit && glm::distance(exit->feet,feet) < .08f) return exit;
            return {};
        }
        const bool blocked = !stopped(cars,car) || !vehicleOpeningClear(cars,place) ||
                             !clearAt(cars,car,world,eye(cars,place));
        if (!blocked && climb->progress < 1.f) return {};
        climb.reset();
        if (blocked && use) *use = {};
        // An interrupted entry returns outside until the sill is crossed.
        // On exit we keep the seat until the landing is checked a second time.
        if ((leaving && !blocked) || (!leaving && blocked && t0 < .5f)) {
            const auto point = outside - vec3(0,player.config().eyeHeight,0);
            if (auto exit = vehicleLanding(world,player,point,input.yawDegrees,input.jump)) return exit;
        }
        return {};
    }
    if (use && (use->kind == VehicleUse::exit || use->kind == VehicleUse::manual)) {
        intent_ = Intent::none;
        intentSeconds_ = 0;
        const auto part = use->part;
        const auto box = cars.pose(car).chassis;
        const bool moving = !settled(cars,place);
        if (part != vehicleOpening(layout,place.seat) ||
            (moving && use->kind == VehicleUse::exit && !vehicleJumpSpeed(cars,place)) ||
            (moving && (place.seat == vehicleTrunk || (box.rotation*vec3(0,1,0)).y < .75f)) ||
            (box.rotation*opening(layout,part).outward).y < -.35f) {
            *use = {};
            return {};
        }
        if (use->kind == VehicleUse::manual) {
            const int old = cars.panels(car).travel[partIndex(part)];
            const float delta = std::clamp(use->fraction-old,-650.f*dt,650.f*dt);
            const auto next = std::uint8_t(std::lround(old+delta));
            if (!tryMoveVehiclePanel(cars,world,car,part,next)) {
                use->fraction = float(old);
                return {};
            }
            if (!moving || next <= old || !vehicleOpeningClear(cars,place)) return {};
        } else {
            const auto result = swingPanel(dt,use->fraction,cars,place,world,part,false);
            if (result == Travel::moving) return {};
            if (result == Travel::blocked) { *use = {}; return {}; }
            if (!moving) {
                startExit(cars,place,world,player,input,true);
                use->kind = climb ? VehicleUse::close : VehicleUse::none;
                return {};
            }
        }
        if (!vehicleJumpSpeed(cars,place)) {
            if (use->kind == VehicleUse::exit) *use = {};
            return {};
        }
        *use = {};
        const auto launch = launchPose(cars,place);
        if (launchClear(cars,place,world,launch))
            climb = VehicleClimb{launch.eye(),0,true,VehicleRoute::bailout};
        return {};
    }
    if (release_ || (intent_ == Intent::none && !input.forward && !input.right)) return {};
    return moveInside(dt,cars,place,world,player,input,available);
}

std::optional<FPSState> VehicleAccess::moveInside(float dt, VehicleLayer& cars, VehicleSeatRef place,
        const CollisionWorld& world, const FPSController& player, const FPSInput& input,
        const VehicleAvailability& available) {
    const auto car = place.car;
    const auto& layout = cars.panelLayout(car);
    const auto part = vehicleOpening(layout,place.seat);
    const auto box = cars.pose(car).chassis;
    const auto door = opening(layout,part);
    const auto direction = cabinDirection(input,box);
    const float outward = glm::dot(direction,door.outward);
    const bool trunk = place.seat == vehicleTrunk;
    Intent request = Intent::none;
    if (outward >= minOpeningAlignment) request = Intent::outward;
    else if (outward <= -minOpeningAlignment) {
        // Backing away while facing an open door pulls it shut. Looking
        // across the row or strafing toward a seat moves there instead.
        const bool pulling = trunk || (input.forward < 0 && !input.right);
        if (pulling && cars.panels(car).travel[partIndex(part)]) request = Intent::close;
        else if (!trunk) request = Intent::across;
    } else if (!trunk && (place.seat < 2 ? -direction.z : direction.z) >= minOpeningAlignment)
        request = Intent::endWindow;

    if (intent_ != request) {
        intent_ = request;
        intentSeconds_ = 0;
        panelFraction_ = 0;
    }
    if (request == Intent::none) return {};
    intentSeconds_ = std::min(intentSeconds,intentSeconds_+std::min(dt,.1f));
    if (intentSeconds_ < intentSeconds) return {};

    // A flooded car can still drift. On land only start a crossing once
    // the chassis and the occupant's seat have both settled.
    if (!world.water().empty() && (request == Intent::outward || request == Intent::across)) {
        std::optional<std::size_t> target;
        if (!trunk) target = request == Intent::across ? oppositeSeat(place.seat) : place.seat;
        if (auto exit = vehicleSwimExit(cars,car,place.seat,world,player,target)) return exit;
    }
    if (!settled(cars,place)) {
        intentSeconds_ = 0;
        return {};
    }
    if (request == Intent::across) {
        intentSeconds_ = 0;
        if (clearAcross(cars,place,world,available))
            climb = VehicleClimb{{},0,false,VehicleRoute::across};
        return {};
    }
    if (request == Intent::endWindow) {
        intentSeconds_ = 0;
        climb = vehicleEscape(cars,place,VehicleRoute::endWindow,world,player);
        return {};
    }
    if (request == Intent::close) {
        if (swingPanel(dt,panelFraction_,cars,place,world,part,true) == Travel::ready) {
            intentSeconds_ = 0;
            release_ = true;
        }
        return {};
    }
    if ((box.rotation*door.outward).y < -.35f) return {};

    // Keep pushing the door while moving out. If a jammed door's glass
    // was smashed, pull the leaf back into line with the window frame.
    const bool window = !trunk && !vehicleOpeningClear(cars,place) &&
        cars.panels(car).brokenPane(Part(partIndex(Part::LeftGlass)+place.seat));
    if (window) {
        if (!vehicleEscapeOpen(cars,place,VehicleRoute::sideWindow) &&
            swingPanel(dt,panelFraction_,cars,place,world,part,true) != Travel::ready) return {};
        intentSeconds_ = 0;
        climb = vehicleEscape(cars,place,VehicleRoute::sideWindow,world,player);
        return {};
    }
    if (swingPanel(dt,panelFraction_,cars,place,world,part,false) != Travel::ready) return {};
    intentSeconds_ = 0;
    startExit(cars,place,world,player,input,false);
    return {};
}

void VehicleAccess::startExit(const VehicleLayer& cars, VehicleSeatRef place, const CollisionWorld& world,
                              const FPSController& player, const FPSInput& input, bool closing) {
    const auto car = place.car;
    if (!stopped(cars,car)) {
        climb = vehicleEscape(cars,place,VehicleRoute::door,world,player);
        return;
    }
    const auto& layout = cars.panelLayout(car);
    const auto door = opening(layout,vehicleOpening(layout,place.seat));
    const auto box = cars.pose(car).chassis;
    const auto land = [&](vec3 local) {
        local.y = -vehiclePivotHeight;
        const auto exit = vehicleLanding(world,player,worldPoint(box,local),input.yawDegrees,input.jump);
        if (!exit) return false;
        const auto outside = exit->feet + vec3(0,player.config().eyeHeight,0);
        if (!clearRoute(cars,place,world,outside)) return false;
        climb = VehicleClimb{outside,0,true};
        return true;
    };
    if (closing) {
        // Land beyond the swing so pulling the door shut won't shove the
        // walking capsule back against the sill. Prefer the handle end.
        if (place.seat == vehicleTrunk) {
            if (land(door.sill+1.15f*door.outward)) return;
        } else {
            const auto radius = door.width+player.config().radius+.08f;
            for (float along : {.90f,.75f,1.05f}) {
                const float z = along*door.width;
                const auto away = std::sqrt(std::max(0.f,radius*radius-z*z));
                if (land(door.sill+away*door.outward+vec3(0,0,(along-.68f)*door.width))) return;
            }
        }
    }
    for (float distance : {.76f,.58f,1.f})
        if (land(door.sill+distance*door.outward)) return;
    // The usual standing exit may lack headroom under an obstruction.
    climb = vehicleEscape(cars,place,VehicleRoute::door,world,player);
}
} // namespace viewer
