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
    const float brace = pulse(0, .24f, .4f, .74f);
    const float tuck = pulse(.015f, .32f, .63f, .97f);
    pose.vaultSupport = pulse(.025f, .24f, .40f, .64f);
    pose.torsoYaw = pose.pelvisYaw = yaw;
    pose.pelvis = glm::mix(pose.pelvis, root_ + .31f * up - .22f * forward, tuck);
    auto& gait = pose.gait;
    gait.hips = glm::slerp(gait.hips, pitch(47), brace);
    gait.chest = glm::slerp(gait.chest, pitch(49), brace);
    gait.head = glm::slerp(gait.head, pitch(-75), brace);
    // Both palms stay on the near lip until push-off. Stagger the legs so
    // one knee comes through first, then reach for the floor on the far side.
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.f : 1.f;
        const float clearance = .046f + .18f * (1.f - glm::smoothstep(.15f, .24f, t));
        pose.supports[i] = {path.ledge + .21f * side * right + .06f * forward + clearance * up, up};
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
