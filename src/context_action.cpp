#include "context_action.hpp"
#include "player_interaction.hpp"
#include "physics_world.hpp"
#include "vehicle_layer.hpp"
#include "window_layer.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
constexpr float reach = 1.5f;
constexpr float panelReach = 1.8f;
constexpr float halfway = 45.f;
} // namespace

VehicleUse seatAction(const Camera& camera, const CollisionWorld& world, VehicleSeatRef seat, bool driving) {
    VehicleUse controls;
    controls.toggleDriving = seat.seat == 0;
    if (driving || !world.vehicles()) return controls;
    const auto& cars = *world.vehicles();
    const auto& layout = cars.panelLayout(seat.car);
    const auto opening = vehicleOpening(layout,seat.seat);
    if (seat.seat == vehicleTrunk) return {VehicleUse::exit,seat,opening};

    // Target the full-height pane even when its visible strip is down. Its
    // door hinge still follows the actual pose and pillars still occlude it.
    const auto hit = cars.panelHit(camera.position(),camera.direction(),panelReach,seat.car);
    if (hit && hit->car == seat.car && (vehicleSlider(hit->part) || hit->part == opening)) {
        if (!world.lineOfSight(camera.position(),hit->point)) return {};
        if (vehicleSlider(hit->part)) {
            if (cars.panels(seat.car).brokenPane(hit->part)) return {};
            const auto travel = cars.panels(seat.car).travel[partIndex(hit->part)];
            return {travel >= 128 ? VehicleUse::raise : VehicleUse::lower,seat,hit->part};
        }
        return {VehicleUse::exit,seat,opening};
    }
    return controls;
}

namespace {
bool swingDoor(float dt, DoorLayer& doors, std::size_t id, const CollisionWorld& world, float target) {
    const auto& p = doors.panel(id);
    const float angle = doors.angle(id);
    const float error = target-angle;
    if (std::abs(error) < .002f) {
        doors.swing(id,0);
        return false;
    }
    // Static masonry is deliberately absent from the hinge solver. Sweep
    // the inset panel ahead by a braking distance, excluding its own body.
    // Box3D still solves the actual motion, contacts and hinge restraint.
    const float width = 2*p.halfExtents.x;
    const float speed = std::clamp(10*error,-2.2f,2.2f);
    const float advance = std::min(std::abs(error),std::abs(speed)*std::max(dt,PhysicsWorld::fixedStepSeconds)
                                    + speed*speed*width/32.f);
    const int steps = std::max(1,int(std::ceil(width*advance/.025f)));
    for (int i=1;i<=steps;++i) {
        const float a = angle + std::copysign(advance*i/steps,error);
        const auto turn = glm::angleAxis(-a,glm::vec3(0,1,0));
        auto half = p.halfExtents;
        half.x *= .94f;
        half.y *= .97f;
        const CollisionBox box{p.hinge + turn*(p.center-p.hinge),half,turn*p.rotation};
        if (world.panelBlocked(box,{id})) {
            doors.swing(id,0);
            return true;
        }
    }
    doors.swing(id,speed);
    return true;
}

bool swingWindow(float dt, WindowLayer& layer, std::uint32_t id, const CollisionWorld& world, float target) {
    const auto angle = layer.state(id).angle;
    const int change = std::clamp(int(target*100)-angle,-int(std::round(18000*dt)),int(std::round(18000*dt)));
    const int steps = std::max(1,int(std::ceil(layer.leaf(id).width*glm::radians(.01f*std::abs(change))/.02f)));
    for (int i=1;i<=steps;++i) {
        const auto next = std::uint16_t(angle+change*i/steps);
        for (const auto& box : layer.colliders(id,next))
            if (world.panelBlocked(box,{SIZE_MAX,id})) return false;
    }
    layer.setAngle(id,(angle+change)*.01f);
    return layer.state(id).angle != target*100;
}
} // namespace

void ContextAction::select(const Camera& camera, const DoorLayer& doors, const CollisionWorld& world, bool rear) {
    const auto eye = camera.position(), aim = camera.direction();
    auto* windows = world.windows();
    auto* cars = world.vehicles();
    const auto door = doors.raycast(eye,aim,reach);
    const auto sash = windows ? windows->pick(eye,aim,reach,true) : std::nullopt;
    const auto panel = cars ? cars->panelHit(eye,aim,panelReach) : std::nullopt;
    if (panel && (!door || panel->distance < door->distance) && (!sash || panel->distance < sash->distance)) {
        auto part = panel->part;
        // A lifting hatch includes its rear glass. Fixed rear panes and
        // independently sliding side glass aren't boarding controls.
        if (part == VehiclePart::BackLeft || part == VehiclePart::BackRight) {
            for (const auto& area : cars->panelLayout(panel->car).areas)
                if (area.part == part) { part = area.hinge; break; }
        }
        const auto place = vehiclePlaceForOpening(*cars,panel->car,part,rear);
        if (place && world.lineOfSight(eye,panel->point)) vehicle = {VehicleUse::enter,*place,part};
    } else if (sash && (!door || sash->distance < door->distance)) {
        if (!world.lineOfSight(eye,sash->point)) return;
        window_ = sash->id;
        targetDegrees_ = windows->state(*window_).angle >= halfway*100 ? 0 : 90;
    } else if (door && world.lineOfSight(eye,door->point)) {
        door_ = door->door;
        const auto angle = doors.angle(*door_);
        targetDegrees_ = std::abs(angle) >= glm::radians(halfway) ? 0 :
            (doors.panel(*door_).inward ? -90.f : 90.f);
        remaining_ = 1.6f;
    }
}

std::string ContextAction::prompt(const Camera& camera, const DoorLayer& doors, const CollisionWorld& world,
                                  bool rear, const VehicleAvailability& available) {
    ContextAction preview;
    preview.select(camera,doors,world,rear);
    if (preview.door_) return preview.targetDegrees_ == 0 ? "Enter to close door" : "Enter to open door";
    if (preview.window_) return preview.targetDegrees_ == 0 ? "Enter to close window" : "Enter to open window";
    if (preview.vehicle.kind != VehicleUse::enter) {
        if (const auto* cars = world.vehicles()) {
            const auto entry = vehicleApproach(*cars,camera.position(),camera.yawDegrees(),rear,available);
            if (entry) return vehicleEntryLabel(*cars,*entry);
        }
        return {};
    }
    const auto place = preview.vehicle.place;
    if (available && !available(place.car,place.seat)) return {};
    return vehicleEntryLabel(*world.vehicles(),place,true);
}

bool ContextAction::heldBy(const PlayerInteraction& hands) const {
    if (door_) return door_ == hands.grabbedDoor();
    if (window_) return window_ == hands.grabbedWindow();
    if (vehicle.kind == VehicleUse::none) return false;
    const auto grip = hands.grabbedPanel();
    return grip && grip->first == vehicle.place.car && grip->second == vehicle.part;
}

bool ContextAction::conflicts(const PlayerInteraction& hands, const ContextAction& other) const {
    if (heldBy(hands)) return true;
    if (door_) return door_ == other.door_;
    if (window_) return window_ == other.window_;
    return vehicle.kind != VehicleUse::none && other.vehicle.kind != VehicleUse::none &&
           other.vehicle.place.car == vehicle.place.car && other.vehicle.part == vehicle.part;
}

void ContextAction::dragSeatDoor(const Camera& camera, const CollisionWorld& world, VehicleSeatRef seat,
                                 bool held, glm::vec2 pixels) {
    if (!held || seat.seat == vehicleTrunk || !world.vehicles()) {
        if (vehicle.kind == VehicleUse::manual) vehicle = {};
        return;
    }
    const auto& cars = *world.vehicles();
    if (vehicle.kind == VehicleUse::none) {
        const auto request = seatAction(camera,world,seat,false);
        if (request.kind != VehicleUse::exit) return;
        vehicle = request;
        vehicle.kind = VehicleUse::manual;
        vehicle.fraction = cars.panels(seat.car).travel[partIndex(vehicle.part)];
    }
    if (vehicle.kind != VehicleUse::manual) return;
    const auto side = cars.pose(seat.car).chassis.rotation * glm::vec3(seat.seat%2 ? 1 : -1,0,0);
    const auto yaw = glm::radians(camera.yawDegrees());
    const glm::vec3 right(-std::sin(yaw),0,std::cos(yaw));
    // Push forward from inside. Horizontal motion contributes when facing along the car.
    const float drag = pixels.y + pixels.x*glm::dot(right,side);
    vehicle.fraction = std::clamp(vehicle.fraction+1.6f*drag,0.f,255.f);
}

std::optional<std::size_t> ContextAction::update(float dt, bool pressed, const Camera& camera, DoorLayer& doors,
        const CollisionWorld& world, PlayerInteraction& hands, bool rear, std::optional<VehicleSeatRef> seat,
        bool driving, const Blocked& blocked) {
    if (pressed && seat) {
        const auto request = seatAction(camera,world,*seat,driving);
        if (request.toggleDriving) vehicle.toggleDriving = true;
        else vehicle = request;
    } else if (pressed) {
        *this = {};
        select(camera,doors,world,rear);
    }
    if (!door_ && !window_ && vehicle.kind == VehicleUse::none) return {};
    if ((hands.grabbing() && !(pressed && heldBy(hands))) || (blocked && blocked(*this))) {
        const bool toggle = vehicle.toggleDriving;
        *this = {};
        vehicle.toggleDriving = toggle;
        return {};
    }
    // Let Enter take over the player's own drag of this exact panel.
    if (hands.grabbing()) hands.cancel();
    if (door_) {
        if (seat || !doors.present(*door_) || glm::distance(camera.position(),doors.panel(*door_).center)>2.5f) {
            door_.reset();
            return {};
        }
        const auto latch = pressed ? door_ : std::nullopt;
        remaining_ -= dt;
        if (remaining_ <= 0 || !swingDoor(dt,doors,*door_,world,glm::radians(targetDegrees_))) door_.reset();
        return latch;
    }
    if (window_) {
        auto* w = world.windows();
        if (seat || !w || !w->present(*window_) || glm::distance(camera.position(),w->opening(*window_).center)>2.5f ||
            !swingWindow(dt,*w,*window_,world,targetDegrees_)) window_.reset();
    }
    return {};
}
} // namespace viewer
