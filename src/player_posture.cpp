#include "player_locomotion.hpp"

#include "collision_world.hpp"
#include "fps_controller.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
using glm::vec3;
constexpr vec3 up{0, 1, 0}, left{1, 0, 0}, front{0, 0, 1};
glm::quat pitch(float degrees) { return glm::angleAxis(glm::radians(degrees), left); }
glm::quat facing(float yaw) { return glm::angleAxis(glm::radians(90.f - yaw), up); }
float toward(float from, float to, float t) { return from + t * std::remainder(to - from, 360.f); }

// Probe from the local support plane. If a limb reaches out over an edge
// keep its natural extension instead of snapping it down to another floor.
vec3 floorPoint(const CollisionWorld& world, vec3 point, bool airborne) {
    if (!airborne) {
        const auto hit = world.walkingGroundAt(point.x, point.z, point.y - .30f, point.y + .28f);
        if (hit && hit->normal.y >= .7071f) point.y = hit->height;
    }
    return point;
}

} // namespace

void PlayerLocomotion::crouch(float weight) {
    auto& pose = result_;
    auto& gait = pose.gait;
    // Measure the setback in the chest frame. The hips turn diagonally
    // while sliding along a wall, but the camera continues facing it.
    const auto forward = facing(pose.torsoYaw) * front;
    // Sink behind the heels and fold at the waist. The head counter-rotates
    // so the line of sight stays near the controller's one-metre crouch eye.
    const auto squat = root_ + .37f * up - .425f * forward + .38f * (pose.pelvis - root_ - hipHeight * up);
    pose.pelvis = glm::mix(pose.pelvis, squat, weight) - .13f * weight * (1.f - weight) * up;
    const glm::quat rest(1, 0, 0, 0);
    gait.hips = pitch(25 * weight) * glm::slerp(gait.hips, rest, weight * .85f);
    gait.chest = pitch(22 * weight) * glm::slerp(gait.chest, rest, weight * .8f);
    gait.head = glm::slerp(gait.head, pitch(-42), weight);
    for (int i = 0; i < 2; ++i) {
        auto& side = gait.sides[i];
        const float sign = i == 0 ? 1.f : -1.f;
        // Keep some of the recorded opposing arm swing, with bent elbows
        // outside the knees even at the bottom of the squat.
        const auto open = glm::angleAxis(.29f * sign, front);
        side.arm = glm::slerp(side.arm, pitch(-55) * open, .77f * weight);
        side.forearm = glm::slerp(side.forearm, pitch(-80), .85f * weight);
    }
}

void PlayerLocomotion::vault(const PlayerVault& path) {
    auto& pose = result_;
    const auto t = path.progress;
    const auto pulse = [t](float in, float full, float release, float out) {
        return glm::smoothstep(in, full, t) * (1 - glm::smoothstep(release, out, t));
    };
    const auto forward = glm::normalize((path.landing - path.start) * vec3(1, 0, 1));
    const auto right = glm::cross(forward, up);
    const float yaw = glm::degrees(std::atan2(forward.z, forward.x));
    pose.torsoYaw = pose.pelvisYaw = yaw;
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.f : 1.f;
        const float reach = 1.f - glm::smoothstep(.14f, .24f, t);
        const float inset = path.climb ? .06f - .26f * reach : .06f;
        pose.supports[i] = {path.ledge + .21f * side * right + inset * forward + (.046f + .18f * reach) * up, up};
    }
    if (path.climb) return climb(path, forward, right);
    const float brace = pulse(0, .24f, .4f, .74f);
    const float tuck = pulse(.015f, .32f, .63f, .97f);
    pose.vaultSupport = pulse(.025f, .24f, .40f, .64f);
    pose.pelvis = glm::mix(pose.pelvis, root_ + .31f * up - .22f * forward, tuck);
    auto& gait = pose.gait;
    gait.hips = glm::slerp(gait.hips, pitch(47), brace);
    gait.chest = glm::slerp(gait.chest, pitch(49), brace);
    gait.head = glm::slerp(gait.head, pitch(-75), brace);
    // Both palms stay on the near lip until push-off. Stagger the legs so
    // one knee comes through first, then reach for the floor on the far side.
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.f : 1.f;
        const float pass = glm::smoothstep(.23f + i * .16f, .69f + i * .16f, t);
        const auto sole = root_ + .165f * side * right + glm::mix(-.47f, .17f, pass) * forward +
                          (.055f + .02f * std::sin(glm::pi<float>() * pass)) * up;
        auto& leg = pose.legs[i];
        leg.foot.sole = glm::mix(leg.foot.sole, sole, tuck);
        leg.foot.normal = glm::normalize(glm::mix(leg.foot.normal, up + (.77f - pass) * forward, tuck));
        leg.foot.yawDegrees = yaw;
        leg.ankle = leg.foot.sole + ankleHeight * leg.foot.normal;
        leg.landing = leg.foot;
        leg.planted = false;
    }
}

void PlayerLocomotion::climb(const PlayerVault& path, vec3 forward, vec3 right) {
    auto& pose = result_;
    const float t = path.progress;
    const float pull = glm::smoothstep(.19f, .51f, t);
    const float brace = glm::smoothstep(0.f, .22f, t) * (1 - glm::smoothstep(.55f, .94f, t));
    pose.vaultSupport = glm::smoothstep(.01f, .24f, t) * (1 - glm::smoothstep(.54f, .71f, t));

    // Reach higher ledges upright, pull the hips to hand height and fold
    // over the palms before transferring the weight to the leading leg.
    const float high = glm::smoothstep(1.05f, 1.55f, path.ledge.y - path.start.y);
    auto hips = root_ - .22f * forward;
    const float low = std::min(path.start.y + .96f, path.ledge.y + .05f);
    hips.y = glm::mix(low, path.ledge.y + .34f, pull);
    pose.pelvis = glm::mix(pose.pelvis, hips, brace);
    const float bend = glm::mix(24.f - 10.f * high, 47.f, pull);
    auto& gait = pose.gait;
    gait.hips = glm::slerp(gait.hips, pitch(bend), brace);
    gait.chest = glm::slerp(gait.chest, pitch(bend), brace);
    gait.head = glm::slerp(gait.head, pitch(-1.6f * bend), brace);
    for (int i = 0; i < 2; ++i) {
        auto& leg = pose.legs[i];
        const float side = i == 0 ? -1.f : 1.f;
        const float swing = glm::smoothstep(.38f + .17f * i, .69f + .16f * i, t);
        const float weight = glm::smoothstep(.04f, .22f, t);
        const float lift = glm::smoothstep(.18f, .48f, t);
        const float rise = std::max(path.start.y + .065f - root_.y,
            glm::mix(-.18f * i, .045f, lift) + .06f * swing * (1 - swing));
        const auto sole = root_ + .16f * side * right + glm::mix(-.24f - .22f * i, .12f, swing) * forward + rise * up;
        leg.foot.sole = glm::mix(leg.foot.sole, sole, weight);
        leg.foot.normal = glm::normalize(glm::mix(leg.foot.normal, up + (.7f - .8f * swing) * forward, weight));
        leg.foot.yawDegrees = pose.pelvisYaw;
        // Clear the takeoff floor with the toes. Once over the lip, plant
        // the lead foot first and stand up over stationary soles.
        leg.foot.sole.y = std::max(leg.foot.sole.y, path.start.y + .19f * std::abs(glm::dot(leg.foot.normal, forward)));
        const float plant = glm::smoothstep(.54f + .14f * i, .72f + .14f * i, t);
        leg.foot.sole = glm::mix(leg.foot.sole, leg.landing.sole, plant);
        leg.foot.normal = glm::normalize(glm::mix(leg.foot.normal, leg.landing.normal, plant));
        leg.planted = plant == 1;
        leg.ankle = leg.foot.sole + ankleHeight * leg.foot.normal;
    }
}

void PlayerLocomotion::crawl(float dt, const FPSState& player, const CollisionWorld& world, float prone) {
    auto& pose = result_;
    const float yaw = player.bodyYawDegrees;
    const float turn = std::abs(glm::radians(std::remainder(yaw - lastYaw_, 360.f)));
    // One crawl cycle per 84 cm of actual travel. Turning sweeps the
    // trailing body around the head, even if the controller does not move.
    const float travel = pose.airborne ? 0.f : pose.speed * dt + .45f * turn;
    crawlPhase_ = glm::fract(crawlPhase_ + travel / .84f);
    const float drive = dt > 0 ? glm::smoothstep(.01f, .20f, travel / dt) : 0.f;
    crawlWeight_ = glm::mix(crawlWeight_, drive, 1.f - std::exp(-13.f * dt));
    const float cycle = glm::two_pi<float>() * crawlPhase_;
    const float stroke = std::sin(cycle) * crawlWeight_;
    const float recovery = std::cos(cycle) * crawlWeight_;

    const auto normal = !pose.airborne && player.groundNormal.y > .7f
                        ? glm::normalize(player.groundNormal) : up;
    const auto lateral = glm::normalize(glm::cross(normal, facing(yaw) * front));
    const auto forward = glm::cross(lateral, normal);
    const auto surface = glm::quat_cast(glm::mat3(lateral, normal, forward));
    const auto anchor = floorPoint(world, root_, pose.airborne);
    const auto pelvis = floorPoint(world, anchor - .70f * forward, pose.airborne)
                        + .15f * normal - .039f * stroke * lateral;
    pose.pelvis = glm::mix(pose.pelvis, pelvis, prone);
    pose.pelvisYaw = toward(pose.pelvisYaw, yaw, prone);
    pose.torsoYaw = toward(pose.torsoYaw, yaw, prone);
    auto& gait = pose.gait;
    const auto slope = glm::inverse(facing(yaw)) * surface;
    gait.hips = glm::slerp(gait.hips, slope * pitch(93) * glm::angleAxis(.105f * stroke, up), prone);
    gait.chest = glm::slerp(gait.chest, pitch(-12) * glm::angleAxis(-.20f * stroke, up), prone);
    gait.head = glm::slerp(gait.head, pitch(-53), prone);
    for (int i = 0; i < 2; ++i) {
        const float sign = i == 0 ? 1.f : -1.f;
        const auto out = sign * lateral;
        // Let both legs trail nearly straight at rest.
        const float push = .08f + .42f * crawlWeight_ - .5f * sign * stroke * direction_.x;
        const float lift = std::max(0.f, sign * recovery);
        auto& leg = pose.legs[i];
        // Stagger the legs as the knees come down, then roll onto the
        // toes. Reversing the posture retraces the same path.
        const float t = glm::smoothstep(.16f * i, .84f + .16f * i, prone);
        const auto trail = pelvis - normal * .15f - forward * (.83f - .21f * push)
                           + out * (.125f + .072f * push + .065f * stroke * direction_.y);
        const auto ankle = floorPoint(world, trail, pose.airborne) + normal * (.154f - .023f * push + .047f * lift);
        // The longest point below the ankle changes from heel to toe
        // during the roll. Lift through the middle to clear the floor.
        leg.ankle = glm::mix(leg.ankle, ankle, t) + up * (.38f * t * (1.f - t));
        // Fold under the hip before spreading the feet. A sideways
        // ankle offset at maximum flexion would reverse the knee pole.
        const auto hip = pose.pelvis + facing(pose.pelvisYaw) * gait.hips * left * (hipOffset * sign);
        const float tuck = glm::smoothstep(0.f, .25f, t) * (1.f - glm::smoothstep(.55f, .9f, t));
        leg.ankle += tuck * glm::dot(hip - leg.ankle, lateral) * lateral;
        const auto toe = surface * pitch(108.f + 14.f * push) * up;
        const auto roll = glm::slerp(glm::quat(1,0,0,0), glm::quat(leg.foot.normal, toe), t);
        leg.foot.normal = roll * leg.foot.normal;
        leg.foot.yawDegrees = toward(leg.foot.yawDegrees, yaw, t);
        if (t > 0) leg.planted = false;

        // Opposite arm reaches forward as the knee advances. Use the
        // terrain under each hand, independently of the trailing legs.
        const auto hand = anchor + out * .24f + forward * (.16f + .135f * sign * stroke * direction_.x)
                          - out * (.12f * stroke * direction_.y);
        pose.supports[i] = {floorPoint(world, hand, pose.airborne) + normal * (.06f + .09f * lift), normal};
    }
}
} // namespace viewer
