#include "remote_locomotion.hpp"
#include "player_fists.hpp"
#include "player_injury_animation.hpp"
#include "fps_controller.hpp"
#include "ground_items.hpp"
#include "vehicle_layer.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace multiplayer {
namespace {
using glm::vec3;
viewer::PlayerPalette seatedPose(const PlayerState& player, const viewer::VehicleLayer& cars,
                                 const viewer::PlayerSeatFits& fits) {
    const auto car = cars.pose(player.vehicle);
    const auto& chassis = car.chassis;
    const auto inverse = glm::inverse(chassis.rotation);
    const auto& config = cars.config(player.vehicle);
    const auto eye = config.seats.at(player.seat).eyePosition;
    const float yaw = glm::radians(player.yaw), pitch = glm::radians(player.pitch);
    const auto direction = inverse *
        vec3(std::cos(yaw)*std::cos(pitch), std::sin(pitch), std::sin(yaw)*std::cos(pitch));
    viewer::PlayerUpperBody body;
    body.yawOffset = glm::degrees(std::atan2(direction.x, -direction.z));
    body.pitch = glm::degrees(std::asin(std::clamp(direction.y, -1.f, 1.f)));
    // The driver's arms brace the torso against the wheel. Lean sideways
    // in the seat by up to 12 degrees even when looking over a shoulder.
    const bool driver = player.seat == 0;
    body.lean = viewer::playerLeanTransform(vec3(0), 1.7f, driver ? -90.f : body.yawOffset - 90.f,
                                           player.movement.lean * (driver ? .4f : 1.f));
    const auto found = fits.find(config.id);
    const auto fit = found != fits.end() ? found->second :
        viewer::PlayerSeatFit{eye.y + viewer::vehiclePivotHeight - .16f};
    // Each wheel spins about its local Y axis. Average the front axles in
    // chassis space so rolling, suspension travel and body tilt drop out.
    const auto axle = inverse * (vec3(car.wheels[0][1]) + vec3(car.wheels[1][1]));
    const float steering = std::atan2(-axle.z, axle.x);
    auto palette = viewer::seatedPlayerSkinMatrices(body, fit, driver, steering);
    auto world = glm::mat4_cast(chassis.rotation);
    world[3] = {chassis.center + chassis.rotation * eye, 1};
    for (std::size_t i = 1; i < palette.size(); ++i) palette[i] = world * palette[i];
    return palette;
}

struct Contact {
    vec3 palm;
    std::optional<glm::quat> orientation;
};
struct Contacts {
    std::optional<Contact> left, right;
};
constexpr float palmSpacing = .115f;

vec3 boxInward(const viewer::BoxPose& box, vec3 point) {
    const auto scale = glm::abs(point / box.halfExtents);
    int axis = scale.y > scale.x ? 1 : 0;
    if (scale.z > scale[axis]) axis = 2;
    vec3 inward(0);
    inward[axis] = point[axis] > 0 ? -1.f : 1.f;
    return inward;
}

Contact boxContact(const viewer::BoxPose& box, vec3 point, vec3 inward) {
    // Keep the fingers tangent to the face in the rotating box's frame.
    const auto along = std::abs(inward.y) > .95f ? vec3(0,0,-1) : vec3(0,1,0);
    const auto across = glm::normalize(glm::cross(along, inward));
    const auto rotation = glm::quat_cast(glm::mat3(across, glm::cross(inward, across), inward));
    return {box.center + box.rotation * point, box.rotation * rotation};
}

Contacts itemContacts(const viewer::GroundItemBody& root, vec3 point) {
    const auto& pose = root.pose;
    const auto& grips = root.item.grips();
    const auto world = [&](vec3 local) { return pose.center + pose.rotation * local; };
    Contacts result{Contact{world(point), {}}, {}};
    // A click within a palm's width can use the authored orientation
    // without snapping the physical grab away from the point picked.
    const auto match = std::find_if(grips.begin(), grips.end(), [&](const viewer::ItemGrip& grip) {
        return glm::distance(grip.position, point) < .04f;
    });
    if (match == grips.end()) return result;
    result.left->orientation = pose.rotation * match->rotation;
    if (match == grips.begin() && grips.size() >= 2 && glm::distance(grips[1].position, point) > palmSpacing)
        result.right = Contact{world(grips[1].position), pose.rotation * grips[1].rotation};
    return result;
}

Contacts propContacts(const PlayerGrip& grip, PlayerPoseSources sources, vec3 shoulders, vec3 right) {
    // Left is the physical grab. Resolve against the live object even when
    // its presentation clock runs ahead of the buffered player sample.
    if (grip.space == PlayerGrip::Space::World) return {Contact{grip.point, {}}, {}};
    if (grip.space == PlayerGrip::Space::GroundItem) {
        if (sources.items) {
            if (const auto root = sources.items->rootBody(grip.id))
                return itemContacts(*root, grip.point);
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
    Contacts result{boxContact(box, point, boxInward(box, point)), {}};
    // Use the nearest point on the visible box for the supporting hand,
    // leaving small objects in one hand when the palms would overlap.
    const auto local = inverse * (shoulders + .19f * right - box.center);
    const auto support = glm::clamp(local, -box.halfExtents, box.halfExtents);
    // At an edge, use the approach direction to turn the palm gradually
    // between adjacent faces. Either face alone would give a 90 degree pop.
    if (glm::distance(support, local) > .0001f && glm::distance(support, point) > palmSpacing)
        result.right = boxContact(box, support, glm::normalize(support - local));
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
        // Both hands are needed to stay on a high ledge, including on a
        // late join with a previous hand action still being interpolated.
        if (!active || (movement.vault && movement.vault->style() == viewer::PlayerVault::Style::ledge))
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
        if (p.vehicle != noVehicle && p.seat != viewer::vehicleTrunk && !p.vehicleClimb) {
            // Cars are predicted independently of the buffered player clock.
            actor.palette = seatedPose(p, *sources.vehicles, seats_);
            actor.seated = true;
            continue;
        }
        const auto& movement = p.movement;
        // An authoritative warp can arrive just as the player buffer
        // empties. A stopped clock must not leave the rig at the old root.
        const bool warp = seconds == actor.time && glm::distance(movement.feet, actor.feet) > .4f;
        const bool reset = created || actor.seated || seconds < actor.time || warp;
        const float dt = reset ? 0 : static_cast<float>(seconds - actor.time);
        if (!reset && dt == 0 && !p.grip) continue;
        const viewer::PlayerGround ground(world, sources.stairs);
        if (reset) actor.motion.reset(movement, ground);
        const bool snapped = reset || (dt > 0 && !actor.motion.update(dt, movement, ground));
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
