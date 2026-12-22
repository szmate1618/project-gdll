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

void PlayerLocomotion::swim(float dt) {
    auto& pose = result_;
    const auto weight = glm::smoothstep(0.f,1.f,pose.posture);
    // Drive the stroke from solved travel so a swimmer pressing against a
    // wall treads in place. Phase stays continuous through a change in pace.
    const float drive = glm::smoothstep(.15f,1.35f,pose.speed);
    swimDrive_ += (drive-swimDrive_)*(1-std::exp(-6.f*dt));
    swimPhase_ = std::fmod(swimPhase_ + dt*(4.f+3.f*swimDrive_),6.2831853f);
    const auto forward = facing(pose.torsoYaw)*front;
    const auto across = facing(pose.torsoYaw)*left;
    const float tilt = 18.f + 36.f*swimDrive_;
    const auto hips = root_ - (.19f+.32f*swimDrive_)*forward +
        (.27f+.21f*swimDrive_+.016f*std::sin(2*swimPhase_))*up;
    pose.pelvis = glm::mix(pose.pelvis,hips,weight);
    pose.pelvisYaw = pose.torsoYaw;
    PlayerGaitPose stroke;
    stroke.hips = pitch(tilt+6);
    stroke.chest = pitch(-6) * glm::angleAxis(.11f*std::sin(swimPhase_),up);
    stroke.head = pitch(-tilt*.9f);
    for (int i=0; i<2; ++i) {
        const float side = i ? -1.f : 1.f;
        const float pull = side*std::sin(swimPhase_);
        const float spread = side*std::cos(swimPhase_);
        auto& arm = stroke.sides[i];
        arm.arm = pitch(-tilt-44.f-(18.f+25.f*swimDrive_)*pull) *
                  glm::angleAxis(side*(.72f-.32f*spread),front);
        arm.forearm = pitch(-42.f-24.f*spread);
        // Keep the kick behind the hips and the leg lengths in the same IK
        // solve as other stances. Neither foot has a terrain contact lock.
        auto& leg = pose.legs[i];
        leg.planted = false;
        const auto ankle = hips - (.23f+.45f*swimDrive_+.12f*spread)*forward +
            side*(.19f+.06f*spread)*across - (.14f+.10f*pull)*up;
        leg.ankle = glm::mix(leg.ankle,ankle,weight);
        leg.foot.normal = glm::normalize(glm::mix(leg.foot.normal,up+1.6f*forward,weight));
        leg.foot.yawDegrees = pose.torsoYaw;
    }
    pose.gait = blendGait(pose.gait,stroke,weight);
}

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
    if (gaits_.hasPostures() && !pose.airborne) return;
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
        auto& palm = pose.supports[i];
        palm = {path.ledge + .21f * side * right + inset * forward + (.046f + .18f * reach) * up, up};
        if (path.fence()) palm.wrist -= .13f * forward;
        if ((path.hands == PlayerVault::Hands::left && i == 1) ||
            (path.hands == PlayerVault::Hands::right && i == 0)) palm.weight = 0;
    }
    if (path.climb) return climb(path, forward, right);
    if (path.style() == PlayerVault::Style::window) {
        pose.vaultSupport = pulse(.04f,.22f,.43f,.65f);
        const float slide = glm::smoothstep(.38f,.65f,t);
        for (auto& palm : pose.supports) palm.wrist += .58f * slide * forward;
        return;
    }
    const bool straddle = path.style() == PlayerVault::Style::straddle;
    const bool hurdle = path.style() == PlayerVault::Style::hurdle;
    const bool speed = path.style() == PlayerVault::Style::speed;
    const float brace = pulse(0, .24f, .4f, .74f);
    const float tuck = pulse(.015f, .32f, .63f, .97f);
    pose.vaultSupport = hurdle ? 0 : pulse(.025f, .24f, .40f, .64f);
    const bool leftHand = path.hands == PlayerVault::Hands::left;
    if (speed) pose.supports[leftHand ? 1 : 0].weight = 0;
    if (straddle) {
        pose.vaultSupport = pulse(.01f,.19f,.52f,.76f);
        pose.pelvisYaw += 64.f * tuck;
        if (path.surface == PlayerVault::Surface::wire) {
            // Alternate palm placements up the mesh before both lock on the rail.
            for (int i = 0; i < 2; ++i) {
                const float advance = glm::smoothstep(.07f + .08f*i,.24f + .08f*i,t);
                pose.supports[i].wrist -= (1-advance) * (.55f+.26f*i) * up;
            }
        }
    }
    const auto offset = hurdle ? .62f * up - .08f * forward : .31f * up - .22f * forward;
    pose.pelvis = glm::mix(pose.pelvis, root_ + offset, tuck);
    auto& gait = pose.gait;
    const auto roll = glm::angleAxis(speed ? (leftHand ? -.31f : .31f) : 0.f, front);
    gait.hips = glm::slerp(gait.hips, roll * pitch(hurdle ? 17 : 47), brace);
    gait.chest = glm::slerp(gait.chest, pitch(hurdle ? 12 : 49), brace);
    gait.head = glm::slerp(gait.head, pitch(hurdle ? -22 : -75), brace);
    // Drive the free arm opposite the leading knee.
    if (hurdle || speed) {
        auto& arm = gait.sides[leftHand ? 1 : 0].arm;
        arm = glm::slerp(arm, pitch(hurdle ? 20 : -45), brace);
        if (hurdle) gait.sides[1].arm = glm::slerp(gait.sides[1].arm, pitch(-72), brace);
    }
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.f : 1.f;
        const float pass = glm::smoothstep(.23f + i * .16f, .69f + i * .16f, t);
        const float arc = std::sin(glm::pi<float>() * pass);
        const float across = speed ? (leftHand ? .29f : -.29f) * pulse(.16f, .38f, .58f, .89f) : 0;
        const float along = hurdle && i == 0 ? glm::mix(-.08f, .37f, pass) : glm::mix(-.47f, .17f, pass);
        auto sole = root_ + (.165f * side + across) * right + along * forward +
                          (.055f + (speed ? .16f : .02f) * arc) * up;
        if (straddle) {
            const float transfer = pulse(.26f,.40f,.60f,.76f);
            const auto split = path.ledge + .15f*side*right - .34f*side*forward + .10f*up;
            sole = glm::mix(sole,split,transfer);
            if (path.surface == PlayerVault::Surface::wire) {
                const float step = pulse(.02f,.10f,.21f,.33f);
                const auto foothold = root_ + .16f*side*right + .18f*forward +
                    (.26f + side*.16f*std::sin(24.f*t))*up;
                sole = glm::mix(sole,foothold,step);
            }
        }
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
    const bool catchLedge = path.style() == PlayerVault::Style::ledge;
    // The tall route pauses at full hand contact. After the catch, line
    // up the weight transfer with the later crossing of the capsule.
    const float pull = catchLedge ? glm::smoothstep(PlayerVault::hangProgress, .60f, t)
                                  : glm::smoothstep(.19f, .51f, t);
    const float over = catchLedge ? .51f + (t - .60f) * (.49f / .40f) : t;
    const float brace = glm::smoothstep(0.f, .22f, t) * (1 - glm::smoothstep(.55f, .94f, over));
    pose.vaultSupport = glm::smoothstep(.01f, .24f, t) * (1 - glm::smoothstep(.54f, .71f, over));

    // Reach higher ledges upright, pull the hips to hand height and fold
    // over the palms before transferring the weight to the leading leg.
    const float high = glm::smoothstep(1.05f, 1.55f, path.ledge.y - path.start.y);
    auto hips = root_ - .22f * (catchLedge ? pull : 1.f) * forward;
    const float low = catchLedge ? path.ledge.y - .89f : std::min(path.start.y + .96f, path.ledge.y + .05f);
    hips.y = glm::mix(low, path.ledge.y + .34f, pull);
    pose.pelvis = glm::mix(pose.pelvis, hips, brace);
    const float bend = glm::mix(catchLedge ? 7.f : 24.f - 10.f * high, 47.f, pull);
    auto& gait = pose.gait;
    gait.hips = glm::slerp(gait.hips, pitch(bend), brace);
    gait.chest = glm::slerp(gait.chest, pitch(bend), brace);
    gait.head = glm::slerp(gait.head, pitch(-1.6f * bend), brace);
    for (int i = 0; i < 2; ++i) {
        auto& leg = pose.legs[i];
        const float side = i == 0 ? -1.f : 1.f;
        const float swing = glm::smoothstep(.38f + .17f * i, .69f + .16f * i, over);
        const float weight = glm::smoothstep(.04f, .22f, t);
        const float lift = glm::smoothstep(.18f, .48f, over);
        const float rise = std::max(path.start.y + .065f - root_.y,
            glm::mix(catchLedge ? .02f : -.18f * i, .045f, lift) + .06f * swing * (1 - swing));
        const auto sole = root_ + .16f * side * right + glm::mix(-.24f - .22f * i, .12f, swing) * forward + rise * up;
        leg.foot.sole = glm::mix(leg.foot.sole, sole, weight);
        leg.foot.normal = glm::normalize(glm::mix(leg.foot.normal, up + (.7f - .8f * swing) * forward, weight));
        leg.foot.yawDegrees = pose.pelvisYaw;
        // Clear the takeoff floor with the toes. Once over the lip, plant
        // the lead foot first and stand up over stationary soles.
        leg.foot.sole.y = std::max(leg.foot.sole.y, path.start.y + .19f * std::abs(glm::dot(leg.foot.normal, forward)));
        const float plant = glm::smoothstep(.54f + .14f * i, .72f + .14f * i, over);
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
    // The lateral track times the reach, the two lift tracks time recovery.
    // Older packs have no low clips and retain their procedural stroke.
    const bool keyed = gaits_.hasPostures();
    auto motion = keyed ? gaits_.prone(crawlPhase_, elapsed_, crawlWeight_) : PlayerGaitPose{};
    const float stroke = keyed ? -motion.sway.x / .039f : std::sin(cycle) * crawlWeight_;

    const auto normal = !pose.airborne && player.groundNormal.y > .7f
                        ? glm::normalize(player.groundNormal) : up;
    const auto lateral = glm::normalize(glm::cross(normal, facing(yaw) * front));
    const auto forward = glm::cross(lateral, normal);
    const auto surface = glm::quat_cast(glm::mat3(lateral, normal, forward));
    const auto anchor = floorPoint(world, root_, pose.airborne);
    const auto pelvis = floorPoint(world, anchor - .70f * forward, pose.airborne)
                        + (.15f + motion.sway.y) * normal - .039f * stroke * lateral;
    pose.pelvis = glm::mix(pose.pelvis, pelvis, prone);
    pose.pelvisYaw = toward(pose.pelvisYaw, yaw, prone);
    pose.torsoYaw = toward(pose.torsoYaw, yaw, prone);
    auto& gait = pose.gait;
    const auto slope = glm::inverse(facing(yaw)) * surface;
    if (keyed) {
        motion.hips = slope * motion.hips;
        gait = blendGait(gait, motion, prone);
    } else {
        gait.hips = glm::slerp(gait.hips, slope * pitch(93) * glm::angleAxis(.105f * stroke, up), prone);
        gait.chest = glm::slerp(gait.chest, pitch(-12) * glm::angleAxis(-.20f * stroke, up), prone);
        gait.head = glm::slerp(gait.head, pitch(-53), prone);
    }
    for (int i = 0; i < 2; ++i) {
        const float sign = i == 0 ? 1.f : -1.f;
        const auto out = sign * lateral;
        // Let both legs trail nearly straight at rest.
        const float push = .08f + .42f * crawlWeight_ - .5f * sign * stroke * direction_.x;
        const float lift = keyed ? motion.sides[i].lift / .047f : std::max(0.f, sign * std::cos(cycle) * crawlWeight_);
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
