#include "remote_locomotion.hpp"
#include "fps_controller.hpp"
#include "ground_items.hpp"
#include "vehicle_layer.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace multiplayer {
namespace {
using glm::vec3;
viewer::PlayerPalette seatedPose(const PlayerState& player, const viewer::VehicleLayer& cars) {
    const auto car = cars.pose(player.vehicle);
    const auto& chassis = car.chassis;
    const auto inverse = glm::inverse(chassis.rotation);
    const auto eye = cars.config(player.vehicle).seats.at(player.seat).eyePosition;
    const float yaw = glm::radians(player.yaw), pitch = glm::radians(player.pitch);
    const auto direction = inverse *
        vec3(std::cos(yaw)*std::cos(pitch), std::sin(pitch), std::sin(yaw)*std::cos(pitch));
    viewer::PlayerUpperBody body;
    body.yawOffset = glm::degrees(std::atan2(direction.x, -direction.z));
    body.pitch = glm::degrees(std::asin(std::clamp(direction.y, -1.f, 1.f)));
    body.lean = viewer::playerLeanTransform(vec3(0), 1.7f, body.yawOffset - 90.f, player.movement.lean);
    // Keep soles above the floor on low cars. A taller cab still uses the
    // same leg lengths and will leave more clearance beneath the feet.
    const float depth = eye.y + viewer::vehiclePivotHeight - .16f;
    // Each wheel spins about its local Y axis. Average the front axles in
    // chassis space so rolling, suspension travel and body tilt drop out.
    const auto axle = inverse * (vec3(car.wheels[0][1]) + vec3(car.wheels[1][1]));
    const float steering = std::atan2(-axle.z, axle.x);
    auto palette = viewer::seatedPlayerSkinMatrices(body, depth, player.seat == 0, steering);
    auto world = glm::mat4_cast(chassis.rotation);
    world[3] = {chassis.center + chassis.rotation * eye, 1};
    for (std::size_t i = 1; i < palette.size(); ++i) palette[i] = world * palette[i];
    return palette;
}

struct Contacts {
    std::optional<vec3> left, right;
};
Contacts propContacts(const PlayerGrip& grip, PlayerPoseSources sources, vec3 shoulders, vec3 right) {
    // Left is the physical grab. Resolve against the live object even when
    // its presentation clock runs ahead of the buffered player sample.
    if (grip.space == PlayerGrip::Space::World) return {grip.point, {}};
    if (grip.space == PlayerGrip::Space::GroundItem) {
        if (sources.items) {
            if (const auto prop = sources.items->prop(grip.id))
                return {prop->pointState(grip.point).point, {}};
        }
        return {};
    }
    if (!sources.boxes || grip.id >= sources.boxes->count() || !sources.boxes->active(grip.id)) return {};
    const auto box = sources.boxes->pose(grip.id);
    const auto inverse = glm::inverse(box.rotation);
    auto point = grip.point;
    if (point == vec3(0)) {
        // A centre constraint has no surface point. Intersect the ray
        // toward the body with the near face instead of burying the palm.
        const auto local = inverse * (shoulders - .19f * right - box.center);
        const auto scale = glm::abs(local / box.halfExtents);
        const float extent = std::max({scale.x, scale.y, scale.z});
        if (extent > 1.f) point = local / extent;
    }
    Contacts result{box.center + box.rotation * point, {}};
    // Use the nearest point on the visible box for the supporting hand,
    // leaving small objects in one hand when the palms would overlap.
    const auto local = inverse * (shoulders + .19f * right - box.center);
    const auto support = glm::clamp(local, -box.halfExtents, box.halfExtents);
    if (support != local && glm::distance(support, point) > .115f)
        result.right = box.center + box.rotation * support;
    return result;
}

void upperBody(viewer::PlayerUpperBody& pose, const PlayerState& player, const viewer::PlayerLocomotionPose& locomotion,
               float dt, bool snap, glm::vec3 displacement, PlayerPoseSources sources) {
    const auto& movement = player.movement;
    const float torsoYaw = locomotion.torsoYaw;
    pose.yawOffset = std::remainder(player.yaw - torsoYaw, 360.f);
    pose.pitch = player.pitch;
    pose.lean = glm::mat4(1);
    vec3 eye{};
    if (movement.lean != 0 || player.grip) {
        viewer::FPSController body;
        body.restoreMovement(movement);
        const auto height = body.eyeHeight();
        eye = body.eyePosition();
        pose.lean = viewer::playerLeanTransform(movement.feet + glm::vec3(0, height, 0), height,
                                               movement.bodyYawDegrees, movement.lean);
    }
    const float angle = glm::radians(torsoYaw);
    const vec3 right(-std::sin(angle), 0, std::cos(angle));
    const auto contacts = player.grip ? propContacts(*player.grip, sources, eye - vec3(0,.26f,0), right)
                                      : Contacts{};

    // Blend flags on the same playback clock as the feet. Discontinuous
    // samples start directly in the new pose, without old hand constraints.
    const auto approach = [&](float value, float target, float duration) {
        if (snap) return target;
        return value + std::clamp(target - value, -dt / duration, dt / duration);
    };
    const bool approximate = !contacts.left && (player.holdingProp || player.handInventoryActive);
    pose.reach = approach(pose.reach, approximate ? 1.f : 0.f, .18f);
    const auto& body = player.melee;
    const float support = glm::smoothstep(1.f, 1.65f, movement.posture);
    for (int i = 0; i < 2; ++i) {
        auto& target = pose.targets[i];
        const auto& contact = i == 0 ? contacts.left : contacts.right;
        if (body.enabled) {
            const auto part = i == 0 ? viewer::PlayerBodyPart::leftFist : viewer::PlayerBodyPart::rightFist;
            const auto fist = static_cast<std::size_t>(part);
            target.palm = glm::vec3(body.parts[fist][3]);
            // The adjacent lower-arm box is centred halfway along the link.
            target.elbow = 2.f * glm::vec3(body.parts[fist - 1][3]) - target.palm;
        } else if (contact) {
            target.palm = *contact;
            target.elbow = eye + (i == 0 ? -.265f : .265f) * right - vec3(0,.46f,0);
        } else if (target.weight > 0) {
            target.palm += displacement;
            target.elbow += displacement;
        }
        // Resting arms can brace against a ledge or the ground. An active
        // hand can still follow its physical target independently.
        const bool active = ((body.striking | body.returning) & (1u << i)) != 0 || (i == 0 && contact);
        const float weight = body.enabled || contact ? (active ? 1.f : 1.f - support) : 0.f;
        target.weight = approach(target.weight, weight, active ? .045f : .12f);
        if (!active) target.weight = std::min(target.weight, 1.f - locomotion.vaultSupport);
    }
}
} // namespace

void RemoteLocomotion::update(const std::vector<PlayerState>& players, std::uint32_t self, double seconds,
                              const viewer::CollisionWorld& world, PlayerPoseSources sources) {
    if (players.size() > maxPlayers) throw std::invalid_argument("Remote player budget exceeded");
    const auto supported = [self, cars = sources.vehicles](const PlayerState& p) {
        if (p.id == self || p.health <= 0) return false;
        return p.vehicle == noVehicle || (cars && p.vehicle < cars->count() && p.seat < cars->config(p.vehicle).seats.size());
    };
    for (auto it = actors_.begin(); it != actors_.end();) {
        const auto present = std::find_if(players.begin(), players.end(), [&](const auto& p) {
            return p.id == it->first && supported(p);
        });
        if (present == players.end()) it = actors_.erase(it);
        else ++it;
    }
    for (const auto& p : players) {
        if (!supported(p)) continue;
        auto [it, created] = actors_.try_emplace(p.id, gaits_);
        auto& actor = it->second;
        if (p.vehicle != noVehicle) {
            // Cars are predicted independently of the buffered player clock.
            actor.palette = seatedPose(p, *sources.vehicles);
            actor.seated = true;
            continue;
        }
        const auto& movement = p.movement;
        const bool reset = created || actor.seated || seconds < actor.time;
        const float dt = reset ? 0 : static_cast<float>(seconds - actor.time);
        if (!reset && dt == 0 && !p.grip) continue;
        if (reset) actor.motion.reset(movement, world);
        const bool snapped = reset || (dt > 0 && !actor.motion.update(dt, movement, world));
        if (snapped) actor.upper = {};
        upperBody(actor.upper, p, actor.motion.pose(), dt, snapped, movement.feet - actor.feet, sources);
        actor.seated = false;
        actor.feet = movement.feet;
        actor.time = seconds;
        actor.palette = viewer::playerSkinMatrices(actor.motion.pose(), actor.upper);
    }
}

const viewer::PlayerPalette* RemoteLocomotion::palette(std::uint32_t id) const {
    const auto it = actors_.find(id);
    return it != actors_.end() ? &it->second.palette : nullptr;
}
} // namespace multiplayer
