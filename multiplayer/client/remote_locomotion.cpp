#include "remote_locomotion.hpp"
#include "player_fall_pose.hpp"
#include "player_fists.hpp"
#include "player_body_ik.hpp"
#include "player_injury_animation.hpp"
#include "fps_controller.hpp"
#include "ground_items.hpp"
#include "vehicle_layer.hpp"
#include "vehicle_escape.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace multiplayer {
bool gripsFirearm(const PlayerState& player) {
    return !player.physical && player.slot < 4 && !player.melee.enabled && !player.grip && !player.holdingProp &&
        !player.handInventoryActive && !player.movement.vault && player.vehicle == noVehicle &&
        player.weaponSwitchRemaining <= 0;
}

namespace {
using glm::vec3;
viewer::PlayerPalette seatedPose(const PlayerState& player, const viewer::VehicleLayer& cars,
                                 const viewer::PlayerSeatFits& fits) {
    const auto& config = cars.config(player.vehicle);
    const auto eye = viewer::vehicleCabinEye(config,player.seat,player.vehicleClimb ? player.vehicleClimb->progress : 0);
    const float yaw = glm::radians(player.yaw), pitch = glm::radians(player.pitch);
    const vec3 direction{std::cos(yaw)*std::cos(pitch), std::sin(pitch), std::sin(yaw)*std::cos(pitch)};
    const auto found = fits.find(config.id);
    // Custom cabs can sit far above the road. Bound the floor estimate to
    // the same range as authored fits so the knee solver can reach it.
    const auto fit = found != fits.end() ? found->second :
        viewer::PlayerSeatFit{std::clamp(eye.y + viewer::vehiclePivotHeight - .16f, .88f, 1.21f)};
    return viewer::vehiclePlayerSkinMatrices(cars.pose(player.vehicle),eye,fit,player.seat==0 && !player.vehicleClimb,
        direction,player.movement.lean,player.vehicleStrike ? &*player.vehicleStrike : nullptr);
}

void upperBody(viewer::PlayerUpperBody& pose, const PlayerState& player, const viewer::PlayerLocomotionPose& locomotion,
               float dt, bool snap, glm::vec3 displacement, const PlayerPoseSources& sources) {
    const auto& movement = player.movement;
    const float torsoYaw = locomotion.torsoYaw;
    pose.yawOffset = std::remainder(player.yaw - torsoYaw, 360.f);
    pose.pitch = player.pitch;
    pose.lean = glm::mat4(1);
    vec3 eye{};
    const bool firearm = sources.firearmContacts && gripsFirearm(player);
    if (movement.lean != 0 || player.grip || firearm) {
        viewer::FPSController body;
        body.restoreMovement(movement);
        const auto height = body.eyeHeight();
        eye = body.eyePosition();
        pose.lean = viewer::playerLeanTransform(movement.feet + glm::vec3(0, height, 0), height,
                                               movement.bodyYawDegrees, movement.lean);
    }
    const float angle = glm::radians(torsoYaw);
    const vec3 right(-std::sin(angle), 0, std::cos(angle));
    const auto contacts = player.grip ? propContacts(*player.grip, sources.boxes, sources.items,
                                                     eye - vec3(0,.26f,0), right)
                                      : firearm ? sources.firearmContacts(player) : viewer::HandContacts{};

    // Blend flags on the same playback clock as the feet. Discontinuous
    // samples start directly in the new pose, without old hand constraints.
    const auto approach = [&](float value, float target, float duration) {
        if (snap) return target;
        return value + std::clamp(target - value, -dt / duration, dt / duration);
    };
    const bool approximate = !contacts.left && (player.holdingProp || player.handInventoryActive);
    pose.reach = approach(pose.reach, approximate ? 1.f : 0.f, .18f);
    const auto body = viewer::displayArms(player.melee);
    pose.armInjury = body.armInjury;
    const float support = glm::smoothstep(1.f, 1.65f, movement.posture);
    pose.punchTurn = pose.punchReach = pose.brace = 0;
    if (body.enabled && !movement.vault && movement.grounded) {
        const float standing = 1.f - support;
        pose.brace = standing * body.guard * (1.f - body.guardBreak);
        for (int i = 0; i < 2; ++i) {
            if (!((body.striking | body.returning) & (1u << i))) continue;
            // Use the solved excursion, including short blocked strikes and
            // retraction. A timer would turn the hips through an obstruction.
            const auto part = std::size_t(i ? viewer::PlayerBodyPart::rightFist : viewer::PlayerBodyPart::leftFist);
            const float distance = glm::distance(vec3(body.parts[part][3]), body.eye);
            const float give = body.outcome == viewer::PunchOutcome::obstacle ? .36f : .14f;
            const float amount = standing * glm::smoothstep(.38f, .76f, distance) * (1.f - body.recoil * give);
            const bool hook = body.styles[i] == viewer::PunchStyle::leftHook ||
                              body.styles[i] == viewer::PunchStyle::rightHook;
            pose.punchReach = std::max(pose.punchReach, amount);
            pose.punchTurn += (i ? 1.f : -1.f) * amount * (hook ? 1.3f : 1.f);
        }
    }
    for (int i = 0; i < 2; ++i) {
        auto& target = pose.targets[i];
        const auto& contact = i == 0 ? contacts.left : contacts.right;
        if (body.enabled) {
            const float previousWeight = target.weight;
            target = viewer::punchTarget(body, i);
            target.weight = previousWeight;
        } else if (contact) {
            target.palm = contact->palm;
            target.orientation = contact->orientation;
            // Give the trigger elbow room outside the stock, even with the
            // support shoulder forward and the wrist close to the chest.
            const float width = firearm && i == 1 && player.slot != 0 ? .50f : .265f;
            target.elbow = eye + (i == 0 ? -width : width) * right - vec3(0,.46f,0);
        } else if (target.weight > 0) {
            target.palm += displacement;
            target.elbow += displacement;
        }
        // Resting arms can brace against a ledge or the ground. An active
        // hand can still follow its physical target independently.
        const bool active = ((body.striking | body.returning) & (1u << i)) != 0 || ((firearm || i == 0) && contact);
        const float weight = body.enabled || contact ? (active ? 1.f : 1.f - support) : 0.f;
        target.weight = approach(target.weight, weight, active ? .045f : .12f);
        // A planted hand takes precedence over an interpolated action.
        if (!active || movement.vault)
            target.weight = std::min(target.weight, 1.f - locomotion.vaultSupport * locomotion.supports[i].weight);
    }
}
} // namespace

RemoteLocomotion::RemoteLocomotion(const std::filesystem::path& clips)
    : gaits_(clips), seats_(viewer::loadPlayerSeatFits(clips.parent_path() / "seats.json")) {}

void RemoteLocomotion::update(const std::vector<PlayerState>& players, std::uint32_t self, double seconds,
                              const viewer::CollisionWorld& world, PlayerPoseSources sources) {
    if (players.size() > maxPlayers) throw std::invalid_argument("Remote player budget exceeded");
    const auto supported = [self, cars = sources.vehicles](const PlayerState& p) {
        if (p.id == self || p.health <= 0) return false;
        return p.vehicle == noVehicle || (cars && p.vehicle < cars->count() && (p.seat == viewer::vehicleTrunk || p.seat < cars->config(p.vehicle).seats.size()));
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
        if (p.physical) {
            actor.palette = viewer::physicalPalette(p.physical->parts);
            actor.seated = true; // Reset foot plants on return to ALS.
            continue;
        }
        if (p.vehicleClimb && p.vehicleClimb->route == viewer::VehicleRoute::bailout) {
            const auto pose = viewer::vehicleJumpPose(*sources.vehicles,{p.vehicle,p.seat},*p.vehicleClimb);
            actor.palette = viewer::physicalPalette(pose.parts);
            actor.seated = true;
            continue;
        }
        if (p.vehicle != noVehicle && p.seat != viewer::vehicleTrunk &&
            (!p.vehicleClimb || p.vehicleClimb->route == viewer::VehicleRoute::across)) {
            // Cars are predicted independently of the buffered player clock.
            actor.palette = seatedPose(p, *sources.vehicles, seats_);
            actor.seated = true;
            continue;
        }
        auto movement = p.movement;
        if (p.vehicleClimb && p.vehicleClimb->emergency())
            movement = viewer::vehicleTraversalPose(*sources.vehicles,{p.vehicle,p.seat},*p.vehicleClimb);
        // An authoritative warp can arrive just as the player buffer
        // empties. A stopped clock must not leave the rig at the old root.
        const bool warp = seconds == actor.time && glm::distance(movement.feet, actor.feet) > .4f;
        const bool reset = created || actor.seated || seconds < actor.time || warp;
        const float dt = reset ? 0 : static_cast<float>(seconds - actor.time);
        if (!reset && dt == 0 && !p.grip && !(sources.firearmContacts && gripsFirearm(p))) continue;
        const viewer::PlayerGround ground(world, sources.stairs);
        if (reset) actor.motion.reset(movement, ground);
        const bool snapped = reset || (dt > 0 && !actor.motion.update(dt, movement, ground));
        if (snapped) actor.upper = {};
        auto pose = actor.motion.pose();
        if (sources.firearmContacts && gripsFirearm(p) && p.slot != 0) {
            // Lead with the support shoulder as in the two-handed view
            // model. Keep the pelvis, planted feet and gaze independent.
            pose.torsoYaw += 25.f * (1.f - glm::smoothstep(1.f,2.f,pose.posture));
        }
        upperBody(actor.upper, p, pose, dt, snapped, movement.feet - actor.feet, sources);
        actor.seated = false;
        actor.feet = movement.feet;
        actor.time = seconds;
        viewer::playerRig::applyKick(pose, p.kick, ground);
        actor.palette = viewer::playerSkinMatrices(pose, actor.upper);
    }
}

const viewer::PlayerPalette* RemoteLocomotion::palette(std::uint32_t id) const {
    const auto it = actors_.find(id);
    return it != actors_.end() ? &it->second.palette : nullptr;
}
} // namespace multiplayer
