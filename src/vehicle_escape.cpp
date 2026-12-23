#include "vehicle_escape.hpp"
#include "vehicle_player.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
using glm::vec3;
bool vehiclePassageClear(const VehicleLayer& cars, std::size_t car, const CollisionWorld& world,
                         vec3 base, float radius, float height) {
    // The tucked head/shoulders clear the frame. Only the selected car's
    // solid core is hollow here. All swung-out leaves and other cars remain.
    auto contacts = world.contacts(base,radius,height,0,0,ContactPolicy::seatedLean);
    cars.appendContacts(base,radius,height,0,contacts,car);
    return std::none_of(contacts.begin(),contacts.end(),[](const auto& c){ return c.depth > .005f; });
}
std::optional<FPSState> vehicleLanding(const CollisionWorld& world, const FPSController& player, vec3 point,
                                       float yaw, bool jump, bool crouch) {
    const auto& config = player.config();
    const float height = crouch ? config.crouchHeight : config.height;
    // Crouched exits start at a sill, up to 2.32 m above the road on the Ural.
    const float searchBelow = crouch ? 2.1f : 1.6f;
    const auto ground = world.groundAt(point.x,point.z,point.y-searchBelow,point.y+.55f);
    if (!ground || ground->normal.y < .707f) return {};
    // Match the walking capsule's tangent point on a slope.
    const float rise = (config.radius+config.skin)/ground->normal.y - config.radius;
    const vec3 feet(point.x,ground->height+rise,point.z);
    if (world.water().immersion(feet) >= .67f*config.height ||
        world.insideBuilding(feet,config.radius,height)) return {};
    for (const auto& c : world.contacts(feet,config.radius,height,0,0,ContactPolicy::player))
        if (c.depth > .002f) return {};
    // Keep the exact landing. A spawn search could cross a wall.
    const auto previous = player.movementState();
    FPSState state;
    state.feet = feet;
    if (crouch) {
        state.stance = state.takeoffStance = PlayerStance::Crouched;
        state.posture = 1;
    }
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

namespace {
using Part = VehiclePart;
using Route = VehicleRoute;
constexpr vec3 up{0,1,0};
struct Opening {
    vec3 inside, through, outward, along;
    bool pullUp;
};

Part escapePart(const VehiclePanelLayout& layout, std::size_t seat, Route route) {
    if (route == Route::door) return vehicleOpening(layout,seat);
    if (route == Route::sideWindow) return Part(partIndex(Part::LeftGlass)+seat);
    return Part(partIndex(seat < 2 ? Part::WindshieldLeft : Part::BackLeft)+seat%2);
}

std::optional<Opening> opening(const VehicleLayer& cars, VehicleSeatRef place, Route route) {
    const auto& layout = cars.panelLayout(place.car);
    const auto part = escapePart(layout,place.seat,route);
    const auto face = std::find_if(layout.areas.begin(),layout.areas.end(),
        [part](const auto& a){ return a.part == part; });
    if (face == layout.areas.end()) return {};
    const auto box = cars.pose(place.car).chassis;
    const auto inside = vehicleSeat(cars,place.car,place.seat);
    const bool end = route == Route::endWindow || part == Part::Trunk;
    const bool door = route == Route::door;
    auto local = face->point(door && !end ? .68f : .5f,door ? 1.f : .5f);
    if (door) local.y += .06f;
    const vec3 axis = end ? vec3(0,0,local.z < 0 ? -1 : 1) : vec3(local.x < 0 ? -1 : 1,0,0);
    const auto outward = box.rotation * axis;
    const bool pullUp = outward.y > .7f;
    // At 90 degrees the outward direction is vertical. Pull onto the
    // exposed side of the car, toward the underbody, away from the glass.
    const auto direction = pullUp ? box.rotation * -up : outward;
    const auto along = glm::normalize(vec3(direction.x,0,direction.z));
    return Opening{inside,box.center+box.rotation*local,outward,along,pullUp};
}

vec3 sample(const Opening& path, const VehicleClimb& climb, float t) {
    const auto outside = climb.outsideEye;
    if (t <= .36f)
        return glm::mix(path.inside,path.through,glm::smoothstep(0.f,.36f,t));
    // Clear the frame before unfolding. On the roof, stay low until the
    // head and shoulders are completely outside the inverted window.
    auto beyond = path.through + path.outward*.56f;
    if (!path.pullUp) {
        beyond = glm::mix(path.through,outside,.82f);
        beyond.y = std::max(path.through.y,outside.y-.63f);
    }
    if (t <= .66f)
        return glm::mix(path.through,beyond,glm::smoothstep(.36f,.66f,t));
    return glm::mix(beyond,outside,glm::smoothstep(.66f,1.f,t));
}

} // namespace

bool vehicleEscapeOpen(const VehicleLayer& cars, VehicleSeatRef place, Route route) {
    if (route == Route::door) return vehicleOpeningClear(cars,place);
    if (place.seat == vehicleTrunk || (route != Route::sideWindow && route != Route::endWindow)) return false;
    const auto& layout = cars.panelLayout(place.car);
    const auto part = escapePart(layout,place.seat,route);
    const auto& panels = cars.panels(place.car);
    if (!panels.brokenPane(part)) return false;
    // A window on a swinging leaf no longer lines up with its frame.
    for (const auto& face : layout.areas) if (face.part == part) {
        const auto width = glm::distance(face.point(0,.5f),face.point(1,.5f));
        if (width < .46f || glm::length(face.up) < .32f) return false;
        return face.hinge == Part::None || !panels.travel[partIndex(face.hinge)];
    }
    return false;
}

bool vehicleEscapeClear(const VehicleLayer& cars, VehicleSeatRef place, const CollisionWorld& world,
                        const VehicleClimb& climb, float from) {
    if (!vehicleEscapeOpen(cars,place,climb.route)) return false;
    const auto path = opening(cars,place,climb.route);
    if (!path || path->outward.y < -.35f || glm::length(cars.pointVelocity(place.car,path->through)) >= .65f)
        return false;
    const auto delta = climb.outsideEye - path->through;
    if (glm::dot(delta,path->along) < .32f || glm::length(delta) > 2.4f) return false;
    // Sweep the tucked shoulders, including on long ticks, without treating
    // the car's walking hull as a wall across its own opening.
    const int steps = std::max(1,int(std::ceil((climb.progress-from)*48)));
    const auto cabinUp = cars.pose(place.car).chassis.rotation*up;
    vec3 previous = sample(*path,climb,from);
    for (int i=0; i<=steps; ++i) {
        const float t = glm::mix(from,climb.progress,float(i)/steps);
        const auto eye = sample(*path,climb,t);
        if (i && !world.lineOfSight(previous,eye)) return false;
        const float unfold = glm::smoothstep(.66f,1.f,t);
        const float radius = glm::mix(.16f,.26f,unfold);
        const float height = glm::mix(.32f,.92f,unfold);
        // The shoulders start below the eyes in the seat frame. On an
        // inverted roof this puts them above the eyes in world space.
        const auto below = glm::mix(.13f*cabinUp+.16f*up,.29f*up,glm::smoothstep(.36f,.66f,t));
        const auto base = eye - glm::mix(below,.80f*up,unfold);
        if (t < .66f) {
            if (!vehiclePassageClear(cars,place.car,world,base,radius,height)) return false;
        } else {
            // Once clear of the sill the bonnet, deck and roof are solid again.
            for (const auto& c : world.contacts(base,radius,height,0,0,ContactPolicy::player))
                if (c.depth > .005f) return false;
        }
        previous = eye;
    }
    return true;
}

std::optional<VehicleClimb> vehicleEscape(const VehicleLayer& cars, VehicleSeatRef place,
                                         const CollisionWorld& world, const FPSController& player) {
    const auto& config = player.config();
    const float eyeHeight = config.crouchHeight - (config.height-config.eyeHeight);
    for (const auto route : {Route::door,Route::sideWindow,Route::endWindow}) {
        if (!vehicleEscapeOpen(cars,place,route)) continue;
        const auto path = opening(cars,place,route);
        if (!path || path->outward.y < -.35f) continue;
        for (const float distance : {1.15f,.90f,.70f,.55f}) {
            auto point = path->through + distance*path->along;
            if (path->pullUp) point.y += .25f;
            else point.y -= .35f;
            const auto exit = vehicleLanding(world,player,point,0,true,true);
            if (!exit || (path->pullUp && exit->feet.y < path->through.y-.35f)) continue;
            VehicleClimb climb{exit->feet+up*eyeHeight,1,true,route};
            if (!vehicleEscapeClear(cars,place,world,climb,0)) continue;
            climb.progress = 0;
            return climb;
        }
    }
    return {};
}

vec3 vehicleEscapeEye(const VehicleLayer& cars, VehicleSeatRef place, const VehicleClimb& climb) {
    const auto path = opening(cars,place,climb.route);
    return path ? sample(*path,climb,climb.progress) : vehicleSeat(cars,place.car,place.seat);
}

FPSState vehicleTraversalPose(const VehicleLayer& cars, VehicleSeatRef place, const VehicleClimb& climb) {
    FPSState pose;
    const auto path = opening(cars,place,climb.route);
    if (!path) return pose;
    const float t = climb.progress;
    const float fold = path->pullUp ? 0.f :
        glm::smoothstep(0.f,.30f,t) * (1-glm::smoothstep(.66f,1.f,t));
    pose.posture = 1+fold;
    pose.stance = fold > .5f ? PlayerStance::Prone : PlayerStance::Crouched;
    pose.bodyYawDegrees = glm::degrees(std::atan2(path->along.z,path->along.x));
    pose.feet = sample(*path,climb,t) - up*glm::mix(1.f,.35f,fold);
    // The animation solver uses the sill for both hands and the crossing
    // direction for the shoulders. The vehicle owns timing and collision.
    auto& motion = pose.vault.emplace();
    motion.ledge = path->through - (path->pullUp ? 0.f : .20f)*up;
    motion.landing = climb.outsideEye-up;
    motion.start = path->inside-up;
    motion.progress = t;
    motion.climb = path->pullUp;
    motion.surface = path->pullUp ? PlayerVault::Surface::vehicle : PlayerVault::Surface::window;
    return pose;
}
} // namespace viewer
