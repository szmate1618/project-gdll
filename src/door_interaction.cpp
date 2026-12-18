#include "door_interaction.hpp"
#include "collision_world.hpp"
#include "window_layer.hpp"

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
void DoorInteraction::pressWindow(const Camera& camera,WindowLayer& layer,std::uint32_t id) {
    release();
    sash_=Sash{&layer,id,camera.position(),layer.state(id).angle*.01f,0};
}
void DoorInteraction::look(Camera& camera, float dx, float dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) return;
    camera.look(dx, dy);
    moveMouse(dx, dy);
}
void DoorInteraction::moveMouse(float dx, float dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) return;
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
