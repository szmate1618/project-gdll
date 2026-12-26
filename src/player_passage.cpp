#include "fps_controller.hpp"

#include "box_layer.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
constexpr glm::vec3 up{0,1,0};
glm::vec3 heading(float yaw) {
    return {std::cos(glm::radians(yaw)), 0, std::sin(glm::radians(yaw))};
}
}

bool FPSController::adaptToPassage(const FPSInput& input, const CollisionWorld& world) {
    // Don't expand back through a jamb, even if the player stops or turns.
    if (traversal_.sideways) {
        const auto hits = world.contacts(feet_, config_.radius, bodyHeight(), config_.skin, 0, ContactPolicy::player);
        traversal_.sideways = std::any_of(hits.begin(), hits.end(), [&](const Contact& hit) {
            return !walkable(hit.normal) && hit.depth > .0001f;
        });
    }
    if (!grounded_ || input.forward < .5f || proneRequested_ || posture_ > 1 || water_.swimming) return false;
    const auto forward = heading(bodyYawDegrees_);
    const auto right = glm::cross(forward,up);
    const auto ahead = feet_ + (config_.radius + .12f) * forward;
    const auto chest = ahead + .9f * up;
    // Both sides must be present and roughly parallel. A player running
    // alongside a single wall always keeps the normal collision radius.
    if (!traversal_.sideways && config_.radius > FPSConfig::sidewaysRadius) {
        const auto left = world.staticSurface(chest, chest - right * .40f);
        if (left && glm::dot(left->normal,right) > .9f) {
            const auto other = world.staticSurface(chest, chest + right * .40f);
            if (other && glm::dot(other->normal,right) < -.9f) {
                const float width = glm::distance(left->point,other->point);
                traversal_.sideways = width >= config_.minimumPassageWidth() && width < 2*(config_.radius+config_.skin);
            }
        }
    }
    // A downward-facing ceiling with a clear approach at crouch height.
    // The ordinary stance solver checks clearance again when standing.
    if (input.crouch) return false;
    const auto low = feet_ + up * (config_.crouchHeight + config_.skin);
    const auto probe = low + forward * (config_.radius + std::clamp(
        glm::length(horizontalVelocity_) * config_.crouchTransitionSeconds, .07f, .8f));
    const auto beam = world.staticSurface(probe, probe + up * (config_.height - config_.crouchHeight));
    return beam && beam->normal.y < -.8f && !world.staticSurface(low,probe);
}

void FPSController::pushObstacles(float dt, const FPSInput& input, const CollisionWorld& world, DoorLayer& doors) const {
    if (!(dt > 0) || !grounded_ || vault_ || !input.run || input.forward < .8f || posture_ != 0 ||
        traversal_.sideways || glm::length(horizontalVelocity_) < config_.walkSpeed) return;
    const auto forward = heading(bodyYawDegrees_);
    const auto chest = feet_ + 1.15f * up;
    const float reach = bodyRadius() + .10f;
    if (const auto door = doors.raycast(chest,forward,reach)) {
        if (!world.staticSurface(chest,door->point))
            doors.applyImpulse(door->door, forward * (240.f * std::min(dt,.05f)), door->point);
        return;
    }
    // The ordinary low push acts near the centre. Apply a higher contact
    // to light props so the physics solver can tip them about their base.
    if (auto* boxes = world.boxes()) {
        const auto hip = feet_ + .51f * up;
        if (const auto box = boxes->raycast(hip,forward,reach)) {
            if (boxes->mass(box->box) < 10 && !world.staticSurface(hip,box->point))
                boxes->applyImpulse(box->box,forward * (50.f * std::min(dt,.05f)),box->point);
        }
    }
}
} // namespace viewer
