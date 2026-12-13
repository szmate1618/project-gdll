#include "remote_locomotion.hpp"
#include "fps_controller.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace multiplayer {
namespace {
void upperBody(viewer::PlayerUpperBody& pose, const PlayerState& player, float torsoYaw,
               float dt, glm::vec3 displacement) {
    const auto& movement = player.movement;
    pose.yawOffset = std::remainder(player.yaw - torsoYaw, 360.f);
    pose.pitch = player.pitch;
    pose.lean = glm::mat4(1);
    if (movement.lean != 0) {
        viewer::FPSController body;
        body.restoreMovement(movement);
        const auto height = body.eyeHeight();
        pose.lean = viewer::playerLeanTransform(movement.feet + glm::vec3(0, height, 0), height,
                                               movement.bodyYawDegrees, movement.lean);
    }

    // Blend flags on the same playback clock as the feet. Discontinuous
    // samples start directly in the new pose, without old hand constraints.
    const auto approach = [&](float value, float target, float duration) {
        if (dt <= 0) return target;
        return value + std::clamp(target - value, -dt / duration, dt / duration);
    };
    pose.reach = approach(pose.reach, player.holdingProp || player.handInventoryActive ? 1.f : 0.f, .18f);
    const auto& body = player.melee;
    for (int i = 0; i < 2; ++i) {
        auto& target = pose.targets[i];
        if (body.enabled) {
            const auto part = i == 0 ? viewer::PlayerBodyPart::leftFist : viewer::PlayerBodyPart::rightFist;
            const auto fist = static_cast<std::size_t>(part);
            target.palm = glm::vec3(body.parts[fist][3]);
            // The adjacent lower-arm box is centred halfway along the link.
            target.elbow = 2.f * glm::vec3(body.parts[fist - 1][3]) - target.palm;
        } else if (target.weight > 0) {
            target.palm += displacement;
            target.elbow += displacement;
        }
        // Keep the resting forearm on the ground during a crawl. An active
        // hand can still follow its physical target independently.
        const bool active = ((body.striking | body.returning) & (1u << i)) != 0;
        const float support = glm::smoothstep(1.f, 1.65f, movement.posture);
        const float weight = body.enabled ? (active ? 1.f : 1.f - support) : 0.f;
        target.weight = approach(target.weight, weight, active ? .045f : .12f);
    }
}
} // namespace

void RemoteLocomotion::update(const std::vector<PlayerState>& players, std::uint32_t self, double seconds,
                              const viewer::CollisionWorld& world) {
    if (players.size() > maxPlayers) throw std::invalid_argument("Remote player budget exceeded");
    const auto supported = [self](const PlayerState& p) {
        return p.id != self && p.health > 0 && p.vehicle == noVehicle;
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
        if (!created && seconds == actor.time) continue;
        const auto& movement = p.movement;
        const float dt = created ? 0 : static_cast<float>(seconds - actor.time);
        const bool continuous = dt > 0 && actor.motion.update(dt, movement, world);
        if (dt <= 0) actor.motion.reset(movement, world);
        upperBody(actor.upper, p, actor.motion.pose().torsoYaw, continuous ? dt : 0, movement.feet - actor.feet);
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
