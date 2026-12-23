#include "door_interaction.hpp"
#include "collision_world.hpp"
#include "window_layer.hpp"
#include "vehicle_layer.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
bool DoorInteraction::press(const Camera& camera, DoorLayer& doors, const CollisionWorld& world) {
    release();
    const auto hit = doors.raycast(camera.position(), camera.direction(), 1.5f);
    if (!hit || !world.lineOfSight(camera.position(), hit->point)) return false;
    // Yaw defines a stable horizontal basis even when looking almost vertically.
    const float yaw = glm::radians(camera.yawDegrees());
    const glm::vec3 forward(std::cos(yaw), 0, std::sin(yaw));
    const auto right = glm::cross(forward, glm::vec3(0, 1, 0));
    grab_ = Grab{&doors, hit->door, hit->localPoint, hit->point - camera.position(), forward, right, glm::vec2(0)};
    return true;
}
void DoorInteraction::pressWindow(const Camera& camera,WindowLayer& layer,std::uint32_t id,glm::vec3 hit) {
    release();
    sash_=Sash{&layer,id,camera.position(),layer.leaf(id).local(hit),layer.state(id).angle*.01f,0};
}
std::optional<glm::vec3> DoorInteraction::panelPoint() const {
    if (grab_ && grab_->doors->present(grab_->door))
        return grab_->doors->pointState(grab_->door, grab_->localPoint).point;
    if (sash_) return sash_->layer->leaf(sash_->id).point(sash_->local.x, sash_->local.y);
    if (!vehicle_) return {};
    const auto& g = *vehicle_;
    const auto& cars = *g.world->vehicles();
    const auto& state = cars.panels(g.car);
    const auto chassis = cars.pose(g.car).chassis;
    const auto transform = cars.panelLayout(g.car).hingeTransform(g.area->hinge, state);
    const auto point = g.local + (g.initialSlide - state.slide(g.area->part)) * g.area->up;
    return chassis.center + chassis.rotation * glm::vec3(transform * glm::vec4(point, 1));
}
bool tryMoveVehiclePanel(VehicleLayer& cars, const CollisionWorld& world, std::size_t car,
                         VehiclePart part, std::uint8_t travel) {
    const auto& layout = cars.panelLayout(car);
    const auto& state = cars.panels(car);
    if (partIndex(part) >= state.travel.size() || state.brokenPane(part)) return false;
    if (state.travel[partIndex(part)] == travel) return true;
    if (!vehicleSlider(part)) {
        const auto leaf = std::find_if(layout.areas.begin(),layout.areas.end(),[&](const auto& a){return a.part==part;});
        if (leaf == layout.areas.end()) return false;
        const auto box = cars.pose(car).chassis;
        const auto point = [&](const glm::mat4& m,glm::vec3 p) {
            return box.center + box.rotation*glm::vec3(m*glm::vec4(p,1));
        };
        auto next = state;
        next.travel[partIndex(part)] = travel;
        const auto start = layout.hingeTransform(part,state);
        const auto end = layout.hingeTransform(part,next);
        for (float t : {.05f,.5f,.95f}) {
            const auto edge = part==VehiclePart::Trunk ? leaf->point(t,0) : leaf->point(1,t);
            if (!world.lineOfSight(point(start,edge),point(end,edge))) return false;
        }
        // A neighboring car can block the middle of the panel without
        // intercepting a free-edge sight ray. Sweep the lower door solid
        // (the upper paint mask can extend beyond the roof in a rollover)
        // or both surfaces of the luggage lid.
        const int from = state.travel[partIndex(part)];
        const int steps = (std::abs(travel-from)+4)/5;
        for (int i=1;i<=steps;++i) {
            next.travel[partIndex(part)] = std::uint8_t(from+(travel-from)*i/steps);
            for (const auto& area : layout.areas) {
                if (area.part != part) continue;
                const auto posed = layout.posed(area,next);
                const auto axes = glm::mat3(glm::normalize(posed.across),glm::normalize(posed.up),posed.normal());
                const CollisionBox panel{box.center+box.rotation*posed.point(.5f,.5f),
                    {.5f*glm::length(posed.across),.5f*glm::length(posed.up),.025f},
                    box.rotation*glm::quat_cast(axes)};
                if (world.panelBlocked(panel,{SIZE_MAX,UINT32_MAX,car})) return false;
                if (part != VehiclePart::Trunk) break;
            }
        }
    }
    cars.movePanel(car,part,travel);
    return true;
}
void DoorInteraction::pressPanel(const Camera& camera,const CollisionWorld& world,const VehiclePanelHit& hit) {
    release();
    auto& cars=*world.vehicles();
    const auto& layout=cars.panelLayout(hit.car);
    const auto& state=cars.panels(hit.car);
    const auto chassis=cars.pose(hit.car).chassis;
    const auto local=glm::conjugate(chassis.rotation)*(hit.point-chassis.center);
    const auto part=hit.part;
    if (partIndex(part)>=state.travel.size()) return;
    const auto area=std::find_if(layout.areas.begin(),layout.areas.end(),[&](const auto& a){return a.part==part;});
    if (area==layout.areas.end()) return;
    const bool door=part<VehiclePart::Trunk;
    const auto outward=chassis.rotation*glm::vec3(partIndex(part)%2 ? 1.f : -1.f,0,0);
    const float yaw=glm::radians(camera.yawDegrees());
    const auto right=glm::vec3(-std::sin(yaw),0,std::cos(yaw));
    const auto anchor=glm::inverse(layout.hingeTransform(area->hinge,state))*glm::vec4(local,1);
    vehicle_=PanelGrab{&world,hit.car,&*area,glm::vec3(anchor),camera.position(),outward,
        float(state.travel[partIndex(part)]),door?glm::dot(right,outward):0.f,state.slide(part)};
}
void DoorInteraction::look(Camera& camera, float dx, float dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) return;
    camera.look(dx, dy);
    moveMouse(dx, dy);
}
void DoorInteraction::moveMouse(float dx, float dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) return;
    if (vehicle_) {
        auto& g=*vehicle_;
        // Pull a side door towards you, lift a lid or pull the glass down.
        const float delta=dx*g.horizontal+(g.area->part==VehiclePart::Trunk?dy:-dy);
        g.target=std::clamp(g.target+delta*1.6f,0.f,255.f);
        return;
    }
    if (sash_) {
        // Push up from outside or pull down from inside to swing into the room.
        const auto& w=sash_->layer->opening(sash_->id);
        const float side=glm::dot(sash_->eye-w.center,w.outward())>0?1.f:-1.f;
        sash_->drag=std::clamp(sash_->drag+side*.5f*dy,-sash_->start,90.f-sash_->start);
        return;
    }
    if (!grab_) return;
    constexpr float metersPerPixel = .004f;
    grab_->drag += glm::vec2(dx, dy) * metersPerPixel;
    // Keep sustained dragging into a hinge stop bounded and easy to reverse.
    grab_->drag = glm::clamp(grab_->drag, glm::vec2(-1.5f), glm::vec2(1.5f));
}
void DoorInteraction::update(const Camera& camera, float dt) {
    if (!std::isfinite(dt) || dt <= 0) return;
    if (vehicle_) {
        auto& g=*vehicle_;
        auto& cars=*g.world->vehicles();
        const auto part=g.area->part;
        const auto& state=cars.panels(g.car);
        const auto grip=*panelPoint();
        if (state.brokenPane(part) || glm::distance(camera.position(),grip)>2.5f ||
            glm::length(cars.velocity(g.car))>1.5f || !g.world->lineOfSight(camera.position(),grip)) {
            release();
            return;
        }
        if (part<VehiclePart::Trunk)
            g.target=std::clamp(g.target+glm::dot(camera.position()-g.eye,g.outward)*240.f,0.f,255.f);
        g.eye=camera.position();
        const float current=state.travel[partIndex(part)];
        const float step=std::max(1.f,650.f*dt);
        const auto amount=std::uint8_t(std::lround(current+std::clamp(g.target-current,-step,step)));
        if (amount==current) return;
        if (!tryMoveVehiclePanel(cars,*g.world,g.car,part,amount)) g.target=current;
        return;
    }
    if (sash_) {
        const auto& s=*sash_;
        const auto& w=s.layer->opening(s.id);
        const auto delta=camera.position()-w.center;
        if (glm::length(delta)>2.5f) { release(); return; }
        const float current=.01f*s.layer->state(s.id).angle;
        const bool outside=glm::dot(delta,w.outward())>=0;
        if (current==0 && outside) { release(); return; }
        const float target=s.start+s.drag-80.f*glm::dot(camera.position()-s.eye,w.outward());
        s.layer->setAngle(s.id,current+std::clamp(target-current,-240.f*dt,240.f*dt));
        if (outside && !s.layer->state(s.id).angle) release();
        return;
    }
    if (!grab_) return;
    auto& grab = *grab_;
    if (!grab.doors->present(grab.door)) { release(); return; }
    const auto state = grab.doors->pointState(grab.door, grab.localPoint);
    const auto target = camera.position() + grab.eyeOffset + grab.right * grab.drag.x + grab.forward * grab.drag.y;
    // Spring stiffness in N/m and damping in N*s/m. Door hinges handle limits;
    // only horizontal forces reach the panel, including while jumping.
    auto force = (target - state.point) * 220.0f - state.velocity * 35.0f;
    force.y = 0;
    const float magnitude = glm::length(force);
    if (magnitude > 180.0f) force *= 180.0f / magnitude;
    // Box3D clears forces on each fixed step. An integrated impulse preserves
    // input across frames with zero or multiple physics steps.
    grab.doors->applyImpulse(grab.door, force * std::min(dt, .1f), state.point);
}
} // namespace viewer
