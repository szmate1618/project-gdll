#include "player_locomotion.hpp"

#include "collision_world.hpp"
#include "fps_controller.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
constexpr glm::vec3 up{0, 1, 0};
constexpr float halfStance = .115f, ankleHeight = .085f, segmentLength = .43f;
constexpr float hipHeight = .925f;

glm::vec3 forward(float degrees) {
    const float angle = glm::radians(degrees);
    return {std::cos(angle), 0, std::sin(angle)};
}
glm::vec3 side(float degrees) { return glm::cross(forward(degrees), up); }
float difference(float to, float from) { return std::remainder(to - from, 360.f); }
float sign(int leg) { return leg == 0 ? -1.f : 1.f; }
glm::vec3 home(glm::vec3 root, float yaw, int leg) {
    return root + side(yaw) * (halfStance * sign(leg));
}

// Keep support local to the player's floor, including on the approach to a step.
std::optional<PlayerFootPose> landing(const CollisionWorld& world, glm::vec3 point, float yaw) {
    const float minimum = point.y - .34f, maximum = point.y + .31f;
    const auto hit = world.walkingGroundAt(point.x, point.z, minimum, maximum);
    if (!hit || hit->normal.y < .7071f) return std::nullopt;
    point.y = hit->height;
    // The ankle can be over a valid tread while the toes are inside the next
    // riser. Back up on this same surface until the whole forefoot fits.
    const auto axis = forward(yaw);
    for (int i = 0; i < 5; ++i) {
        const auto toe = point + axis * .20f;
        const auto ahead = world.walkingGroundAt(toe.x, toe.z, minimum, maximum + .3f);
        if (!ahead || glm::dot(hit->normal, glm::vec3(toe.x, ahead->height, toe.z) - point) < .035f) break;
        auto adjusted = point - axis * .04f;
        const auto support = world.walkingGroundAt(adjusted.x, adjusted.z, minimum, maximum);
        if (!support || std::abs(support->height - point.y) > .04f) break;
        adjusted.y = support->height;
        point = adjusted;
    }
    return PlayerFootPose{point, hit->normal, yaw};
}

// Stay clear of a riser by lifting early on ascent and descending late.
PlayerFootPose swingPose(const PlayerFootPose& a, const PlayerFootPose& b, float t,
                         const PlayerGaitPose::Side& motion) {
    const float s = glm::smoothstep(0.f, 1.f, t);
    glm::vec3 p = glm::mix(a.sole, b.sole, s);
    const float vertical = b.sole.y > a.sole.y ? glm::smoothstep(0.f, .52f, t)
                                             : glm::smoothstep(.48f, 1.f, t);
    // Taper the animation to zero at both contacts. Retain some clearance
    // for procedural turns where the base animation is a standing idle.
    const float arc = 4.f * t * (1.f - t);
    const float lift = .045f + .035f * glm::smoothstep(0.f, .8f, glm::distance(a.sole, b.sole))
                       + .54f * motion.lift;
    p.y = glm::mix(a.sole.y, b.sole.y, vertical) + arc * lift;
    const float yaw = a.yawDegrees + difference(b.yawDegrees, a.yawDegrees) * s;
    const float pitch = arc * std::clamp(motion.pitch * .65f, -.3f, .95f);
    const auto normal = glm::mix(a.normal, b.normal, s) + std::tan(pitch) * forward(yaw);
    return {p, glm::normalize(normal), yaw};
}
} // namespace

void PlayerLocomotion::reset(const FPSState& player, const CollisionWorld& world) {
    pose_ = {};
    elapsed_ = 0;
    unsupportedTime_ = landingAge_ = landingStrength_ = 0;
    initialized_ = true;
    pose_.airborne = !player.grounded;
    root_ = player.feet;
    pose_.gait = gaits_.sample(0, 0, 0);
    placeFeet(player.bodyYawDegrees, world);
    solveLegs(stanceYaw_, 0);
}

void PlayerLocomotion::placeFeet(float yaw, const CollisionWorld& world) {
    swings_ = {};
    gaitSpeed_ = stepWait_ = 0;
    nextFoot_ = 1;
    turning_ = false;
    stanceYaw_ = yaw;
    for (int i = 0; i < 2; ++i) {
        auto& leg = pose_.legs[i];
        const auto p = home(root_, stanceYaw_, i);
        const auto support = pose_.airborne ? std::nullopt : landing(world, p, stanceYaw_);
        leg.foot = leg.landing = support.value_or(PlayerFootPose{p, up, stanceYaw_});
        leg.planted = support.has_value();
    }
}

void PlayerLocomotion::update(float dt, const FPSState& player, const CollisionWorld& world) {
    if (!std::isfinite(dt) || dt <= 0) return;
    glm::vec3 travel = player.feet - root_;
    // Drop locks on teleports, large network corrections and long pauses.
    if (!initialized_ || dt > .1f || glm::length(travel) > .4f + 9.f * dt) {
        reset(player, world);
        return;
    }
    root_ = player.feet;
    elapsed_ += dt;
    if (pose_.airborne && player.grounded) {
        // Reacquire support immediately, retaining the airborne upper body
        // for the landing blend. Small drops need much less compression.
        pose_.airborne = false;
        landingAge_ = 0;
        landingStrength_ = glm::smoothstep(.08f, .4f, unsupportedTime_);
        placeFeet(player.bodyYawDegrees, world);
    }
    // At speed a capsule can briefly lose contact crossing a descending
    // stair edge. Preserve the step through that gap, but release on takeoff.
    unsupportedTime_ = player.grounded ? 0 : unsupportedTime_ + dt;
    if (unsupportedTime_ > .08f || (!player.grounded && player.verticalVelocity > 0)) pose_.airborne = true;
    const auto velocity = glm::vec3(travel.x, 0, travel.z) / dt;
    pose_.speed = glm::length(velocity);
    if (pose_.airborne)
        flight(dt, travel, player, world);
    else
        advanceFeet(dt, velocity, player.bodyYawDegrees, world);
    solveLegs(player.bodyYawDegrees, dt);
}

void PlayerLocomotion::flight(float dt, glm::vec3 travel, const FPSState& player,
                              const CollisionWorld& world) {
    // Estimate the time to support to extend the legs before touchdown.
    // Only the controller can actually land the character.
    float extend = 0;
    if (player.verticalVelocity < 0) {
        const auto floor = world.walkingGroundAt(root_.x, root_.z, root_.y - 1.f, root_.y + .05f);
        if (floor) {
            const float seconds = (root_.y - floor->height) / -player.verticalVelocity;
            extend = 1.f - glm::smoothstep(.02f, .20f, seconds);
        }
    }
    const bool rising = player.verticalVelocity > 0;
    const auto motion = gaits_.airborne(unsupportedTime_, rising);
    const float response = 1.f - std::exp(-14.f * dt);
    // Keep a short step down from throwing both arms out.
    const float reach = rising ? 1.f : glm::smoothstep(.08f, .35f, unsupportedTime_);
    pose_.gait = blendGait(pose_.gait, motion, response * reach);
    const float yaw = player.bodyYawDegrees;
    const auto facing = forward(yaw);
    for (int i = 0; i < 2; ++i) {
        auto& leg = pose_.legs[i];
        const auto& side = motion.sides[i];
        const auto tuck = up * (.72f * side.lift) + facing * (sign(i) * .10f);
        const auto target = home(root_, yaw, i) + (1.f - extend) * tuck;
        const float pitch = (1.f - extend) * std::clamp(side.pitch, 0.f, 1.f);
        const auto normal = std::cos(pitch) * up + std::sin(pitch) * facing;
        const float weight = glm::mix(response, 1.f, extend);
        leg.foot.sole = glm::mix(leg.foot.sole + travel, target, weight);
        leg.foot.normal = glm::normalize(glm::mix(leg.foot.normal, normal, weight));
        leg.foot.yawDegrees = yaw;
        leg.landing = leg.foot;
        leg.planted = false;
    }
}

void PlayerLocomotion::sampleGait(float dt, float interval, glm::vec3 velocity, float yaw) {
    // Reduce forward arm swing while strafing until directional clips are available.
    const float longitudinal = glm::dot(velocity, forward(yaw));
    const float speed = glm::mix(pose_.speed, std::abs(longitudinal), .65f);
    const bool starting = gaitSpeed_ < .06f;
    gaitSpeed_ = glm::mix(gaitSpeed_, speed, 1.f - std::exp(-13.f * dt));
    if (pose_.speed > .08f) {
        const float cyclesPerSecond = .5f / interval;
        auto& phase = pose_.stridePhase;
        phase += dt * cyclesPerSecond;
        // Synchronize to the next landing, even with both legs swinging at a
        // run. Limit corrections so a change of cadence cannot snap the arms.
        float remaining = 1.f, target = phase;
        for (int i = 0; i < 2; ++i) {
            const auto& swing = swings_[i];
            const float time = std::max(0.f, (1.f - swing.progress) * swing.duration - dt);
            if (swing.duration == 0 || time >= remaining) continue;
            remaining = time;
            target = i * .5f - time * cyclesPerSecond;
        }
        const float correction = std::remainder(target - phase, 1.f);
        const float maxCorrection = .45f * dt;
        phase = glm::fract(starting ? target : phase + std::clamp(correction, -maxCorrection, maxCorrection));
    }
    auto gait = gaits_.sample(gaitSpeed_, pose_.stridePhase, elapsed_);
    if (landingStrength_ > 0) {
        landingAge_ += dt;
        // Absorb the impact while the controller is already free to move.
        // Return to the live stride before the source's long settling tail.
        const float weight = landingStrength_ * (1.f - glm::smoothstep(.12f, .48f, landingAge_));
        gait = blendGait(gait, gaits_.landing(landingAge_ * 1.35f), weight);
        const float response = glm::mix(1.f - std::exp(-20.f * dt), 1.f,
                                        glm::smoothstep(.07f, .16f, landingAge_));
        gait = blendGait(pose_.gait, gait, response);
        if (weight == 0) landingStrength_ = 0;
    }
    pose_.gait = gait;
}

void PlayerLocomotion::advanceFeet(float dt, glm::vec3 velocity, float yaw, const CollisionWorld& world) {
    const bool moving = pose_.speed > .08f;
    const bool bothDown = swings_[0].duration == 0 && swings_[1].duration == 0;
    const float turn = difference(yaw, stanceYaw_);
    if (moving) {
        turning_ = false;
        stanceYaw_ += std::clamp(turn, -360.f * dt, 360.f * dt);
    } else if (bothDown && std::abs(difference(stanceYaw_, pose_.legs[0].foot.yawDegrees)) < 5.f &&
               std::abs(difference(stanceYaw_, pose_.legs[1].foot.yawDegrees)) < 5.f) {
        // Let the torso turn first. Follow a larger rotation in alternating pairs.
        turning_ = std::abs(turn) > (turning_ ? 5.f : 35.f);
        if (turning_) {
            stanceYaw_ += std::clamp(turn, -50.f, 50.f);
            nextFoot_ = turn > 0 ? 1 : 0;
        }
    }
    stanceYaw_ = std::remainder(stanceYaw_, 360.f);

    // Time between opposite footfalls. Shorten contact at a run so that there
    // can be a flight phase without dragging a planted foot beyond leg reach.
    const float interval = glm::mix(.42f, .22f, glm::smoothstep(0.f, 5.f, pose_.speed));
    const float contact = std::min(1.12f * interval, .66f / std::max(.1f, pose_.speed));
    const float duration = 2.f * interval - contact;
    stepWait_ -= dt;
    for (int n = 0; n < 2; ++n) {
        const int i = (nextFoot_ + n) % 2;
        const auto& leg = pose_.legs[i];
        if (swings_[i].duration > 0) continue;
        const auto rest = home(root_, stanceYaw_, i);
        auto offset = rest - leg.foot.sole;
        offset.y = 0;
        const float gap = glm::length(offset);
        if (moving) {
            if (!bothDown && pose_.speed < 2.f) continue;
            if (gap < .012f || (stepWait_ > 0 && gap < .34f)) continue;
        } else {
            if (!bothDown) continue;
            if (std::abs(difference(stanceYaw_, leg.foot.yawDegrees)) < 5.f) {
                if (gap < .025f) continue;
                const auto support = landing(world, rest, stanceYaw_);
                if (!support || glm::distance(support->sole, leg.foot.sole) < .025f) continue;
            }
        }
        swings_[i] = {leg.foot, 0, moving ? duration : .175f};
        stepWait_ = moving ? interval : 0;
        nextFoot_ = 1 - i;
        break;
    }

    sampleGait(dt, interval, velocity, yaw);
    for (int i = 0; i < 2; ++i) {
        auto& swing = swings_[i];
        if (swing.duration == 0) continue;
        auto& leg = pose_.legs[i];
        const bool start = swing.progress == 0;
        swing.progress = std::min(1.f, swing.progress + dt / swing.duration);
        const float timeLeft = (1.f - swing.progress) * swing.duration;
        // Aim half a contact period ahead so the body passes over the locked foot.
        const auto rest = home(root_, stanceYaw_, i);
        const auto predicted = rest + velocity * (timeLeft + contact * .5f);
        // A collision or slope transition can change the prediction in one
        // tick. Filter it only while swinging, never after ground contact.
        const float response = start ? 1.f : 1.f - std::exp(-25.f * dt);
        swing.aim = glm::mix(swing.aim, predicted, response);
        swing.aim.y = root_.y;
        auto target = landing(world, swing.aim, stanceYaw_);
        if (!target && swing.progress == 1) target = landing(world, rest, stanceYaw_);
        auto goal = target.value_or(PlayerFootPose{swing.aim, up, stanceYaw_});
        if (!start && timeLeft > 0) {
            const float weight = std::max(response, dt / (timeLeft + dt));
            goal.sole = glm::mix(leg.landing.sole, goal.sole, weight);
        }
        leg.landing = goal;
        leg.foot = swingPose(swing.from, leg.landing, swing.progress, pose_.gait.sides[i]);
        leg.planted = swing.progress == 1 && target.has_value();
        if (swing.progress == 1) swing = {};
    }
}

void PlayerLocomotion::solveLegs(float yaw, float dt) {
    const auto& feet = pose_.legs;
    pose_.pelvisYaw = feet[0].foot.yawDegrees +
        .5f * difference(feet[1].foot.yawDegrees, feet[0].foot.yawDegrees);
    pose_.torsoYaw = pose_.pelvisYaw + std::clamp(difference(yaw, pose_.pelvisYaw), -50.f, 50.f);
    const auto right = side(pose_.pelvisYaw);
    const float previousY = pose_.pelvis.y;
    pose_.pelvis = root_ + (hipHeight + pose_.gait.sway.y * .45f) * up
                        - right * (pose_.gait.sway.x * .7f);
    const auto hips = glm::mat3(-right, up, forward(pose_.pelvisYaw)) * glm::mat3_cast(pose_.gait.hips);
    constexpr float reach = 2.f * segmentLength - .002f;
    for (int i = 0; i < 2; ++i) {
        auto& leg = pose_.legs[i];
        leg.ankle = leg.foot.sole + ankleHeight * leg.foot.normal;
        leg.hip = -sign(i) * .095f * hips[0];
        // Lower the visual pelvis where necessary to keep the support leg in reach.
        auto d = pose_.pelvis + leg.hip - leg.ankle;
        d.y = 0;
        const float drop = std::sqrt(std::max(0.f, reach * reach - glm::dot(d, d)));
        pose_.pelvis.y = std::min(pose_.pelvis.y, leg.ankle.y + drop - leg.hip.y);
    }
    // Ease the rise as the trailing foot unloads on stairs. Downward corrections
    // are constrained by leg reach, so must take effect immediately.
    if (!pose_.airborne && dt > 0 && pose_.pelvis.y > previousY)
        pose_.pelvis.y = glm::mix(previousY, pose_.pelvis.y, 1.f - std::exp(-19.f * dt));
    for (auto& leg : pose_.legs) {
        leg.hip += pose_.pelvis;
        const auto axis = leg.ankle - leg.hip;
        const auto pole = forward(leg.foot.yawDegrees);
        const auto bend = glm::cross(axis, glm::cross(pole, axis));
        const float height = std::sqrt(std::max(0.f, segmentLength * segmentLength - .25f * glm::dot(axis, axis)));
        leg.knee = .5f * (leg.hip + leg.ankle) + height *
            (glm::dot(bend, bend) > 1e-8f ? glm::normalize(bend) : pole);
    }
}
} // namespace viewer
