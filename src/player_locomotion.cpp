#include "player_locomotion.hpp"

#include "collision_world.hpp"
#include "fps_controller.hpp"
#include "player_injury_animation.hpp"
#include "stair_geometry.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
constexpr glm::vec3 up{0, 1, 0};
constexpr float halfStance = PlayerStride::halfStance;
constexpr float stepSpeed = .08f, footClearance = .17f;

glm::vec3 forward(float degrees) {
    const float angle = glm::radians(degrees);
    return {std::cos(angle), 0, std::sin(angle)};
}
glm::vec3 side(float degrees) { return glm::cross(forward(degrees), up); }
float difference(float to, float from) { return std::remainder(to - from, 360.f); }
float footHeading(const PlayerLocomotionPose& pose) {
    const float left = pose.legs[0].foot.yawDegrees;
    return left + .5f * difference(pose.legs[1].foot.yawDegrees, left);
}
float approachYaw(float yaw, float target, float dt, float rate) {
    const float step = difference(target, yaw) * (1.f - std::exp(-20.f * dt));
    return std::remainder(yaw + std::clamp(step, -rate * dt, rate * dt), 360.f);
}
float sign(int leg) { return leg == 0 ? -1.f : 1.f; }
glm::vec3 home(glm::vec3 root, float yaw, int leg) {
    return root + side(yaw) * (halfStance * sign(leg));
}

std::optional<Contact> wallAhead(const CollisionWorld& world, glm::vec3 origin, float yaw) {
    const auto axis = forward(yaw);
    const auto probe = origin + .42f * up;
    auto face = world.staticSurface(probe, probe + .85f * axis);
    if (!face || glm::dot(face->normal, axis) > -.95f) return std::nullopt;
    face->normal = glm::normalize(glm::vec3(face->normal.x, 0, face->normal.z));
    return face;
}

void clearWall(glm::vec3& point, const Contact& face, float clearance) {
    const float gap = glm::dot(point - face.point, face.normal);
    point += std::max(0.f, clearance - gap) * face.normal;
}

// Stay clear of a riser by lifting early on ascent and descending late.
PlayerFootPose swingPose(const PlayerFootPose& a, const PlayerFootPose& b, float t,
                         const PlayerGaitPose::Side& motion, glm::vec3 lateralTravel, bool stairs) {
    const bool uphill = b.sole.y > a.sole.y;
    const float grade = glm::smoothstep(.005f, .08f, 1 - (uphill ? a : b).normal.y);
    const float curb = stairs ? 0 : (1 - grade) * glm::smoothstep(.045f, .12f, std::abs(a.sole.y - b.sole.y));
    // Unweight a foot beside a curb vertically before advancing its toes.
    // On descent, cross the edge before lowering the heel.
    const float s = glm::smoothstep(uphill ? .21f * curb : 0.f, uphill ? 1.f : 1.f - .21f * curb, t);
    // Let the swinging foot follow the sideways motion of the body. Easing
    // the whole lateral stride in world space would drag it through the other leg.
    glm::vec3 p = glm::mix(a.sole, b.sole, s) + (t - s) * lateralTravel;
    const float vertical = uphill ? glm::smoothstep(0.f, .52f - .20f * curb, t)
                                  : glm::smoothstep(.48f + .20f * curb, 1.f, t);
    // Taper the animation to zero at both contacts. Retain some clearance
    // for procedural turns where the base animation is a standing idle.
    const float span = glm::distance(a.sole, b.sole);
    const float lift = .045f + .035f * glm::smoothstep(0.f, .8f, span) + .54f * motion.lift;
    // Scale clearance and pitch to a tap or closing step. Keep the full arc on stairs.
    const float limit = .015f + .15f * span;
    const float rise = glm::smoothstep(.015f, .05f, std::abs(a.sole.y - b.sole.y));
    const float scale = lift > limit ? glm::mix(limit / lift, 1.f, rise) : 1.f;
    const float arc = 4.f * t * (1.f - t) * scale;
    // On continuous grades the shoe follows the slope. A stepped
    // profile would drive the knees too high and slam the heel down.
    p.y = glm::mix(a.sole.y, b.sole.y, glm::mix(vertical, s, grade)) + arc * lift;
    const float yaw = a.yawDegrees + difference(b.yawDegrees, a.yawDegrees) * s;
    const float pitch = (1 - curb) * arc * std::clamp(motion.pitch * .65f, -.3f, .95f);
    const auto normal = glm::mix(a.normal, b.normal, s) + std::tan(pitch) * forward(yaw);
    return {p, glm::normalize(normal), yaw};
}
} // namespace

void PlayerLocomotion::reset(const FPSState& player, PlayerGround ground) {
    pose_ = {};
    legInjury_ = playerLegInjury(player.injuryMovement);
    elapsed_ = 0;
    swimPhase_ = swimDrive_ = 0;
    unsupportedTime_ = landingAge_ = landingStrength_ = 0;
    initialized_ = true;
    pose_.airborne = player.water.swimming || !player.grounded;
    root_ = player.feet;
    crawlPhase_ = crawlWeight_ = 0;
    lastYaw_ = player.bodyYawDegrees;
    pose_.posture = player.posture;
    pose_.gait = gaits_.sample(0, 0, 0, {}, pose_.airborne ? 0 : pose_.posture);
    placeFeet(player.bodyYawDegrees, ground);
    solveLegs(stanceYaw_, 0, player, ground);
}

void PlayerLocomotion::placeFeet(float yaw, PlayerGround ground) {
    swings_ = {};
    pose_.vaultSupport = 0;
    matcher_ = {};
    inertia_.reset();
    previousVelocity_ = {};
    approachVelocity_ = {};
    pivotAge_ = -1;
    direction_ = {1, 0};
    lean_ = {};
    gaitSpeed_ = stepWait_ = brakeWeight_ = 0;
    firstStep_ = true;
    nextFoot_ = 1;
    turning_ = false;
    turn_ = {};
    stanceYaw_ = yaw;
    for (int i = 0; i < 2; ++i) {
        auto& leg = pose_.legs[i];
        const auto p = home(root_, stanceYaw_, i);
        const auto support = pose_.airborne ? std::nullopt : ground.landing(p, stanceYaw_);
        leg.foot = leg.landing = support.value_or(PlayerFootPose{p, up, stanceYaw_});
        leg.planted = support.has_value();
    }
}

bool PlayerLocomotion::update(float dt, const FPSState& player, PlayerGround ground) {
    if (!std::isfinite(dt) || dt <= 0) return false;
    glm::vec3 travel = player.feet - root_;
    // Drop locks on teleports, large network corrections and long pauses.
    if (!initialized_ || dt > .1f || glm::length(travel) > .4f + (9.f + glm::length(player.vehicleCarry)) * dt) {
        reset(player, ground);
        return false;
    }
    if (player.grounded && player.vehicleCarry != glm::vec2(0)) {
        // Keep planted feet and swing targets with the moving rider. Only
        // voluntary travel drives the gait, even when the roof slides away.
        const auto walking = player.horizontalVelocity - player.vehicleCarry;
        const auto shift = travel - glm::vec3(walking.x, 0, walking.y) * dt;
        travel -= shift;
        for (int i = 0; i < 2; ++i) {
            pose_.legs[i].foot.sole += shift;
            pose_.legs[i].landing.sole += shift;
            swings_[i].from.sole += shift;
            swings_[i].aim += shift;
        }
    }
    root_ = player.feet;
    elapsed_ += dt;
    if (pose_.airborne && player.grounded && !player.water.swimming) {
        // Reacquire support immediately, retaining the airborne upper body
        // for the landing blend. Small drops need much less compression.
        pose_.airborne = false;
        landingAge_ = 0;
        landingStrength_ = glm::smoothstep(.08f, .4f, unsupportedTime_);
        placeFeet(player.bodyYawDegrees, ground);
        // A climb can end partway through a rendered frame. Preserve the
        // completed foot plants through the first few millimetres of walking.
        for (int i = 0; i < 2; ++i) {
            const auto& last = result_.legs[i];
            if (last.planted && glm::distance(last.foot.sole, pose_.legs[i].foot.sole) < .035f)
                pose_.legs[i] = last;
        }
    }
    // At speed a capsule can briefly lose contact crossing a descending
    // stair edge. Preserve the step through that gap, but release on takeoff.
    unsupportedTime_ = player.grounded ? 0 : unsupportedTime_ + dt;
    bool falling = unsupportedTime_ > .08f;
    if (falling && !pose_.airborne && unsupportedTime_ < .22f) {
        // The rounded capsule loses contact coming off a curb. Preserve
        // an existing plant when the next floor is still within one step.
        const auto below = ground.world.walkingGroundAt(root_.x, root_.z, root_.y - .30f, root_.y + .04f);
        if (below && below->normal.y >= .7071f && (pose_.legs[0].planted || pose_.legs[1].planted))
            falling = false;
    }
    if (player.water.swimming || player.vault || falling || (!player.grounded && player.verticalVelocity > 0))
        pose_.airborne = true;
    const auto velocity = glm::vec3(travel.x, 0, travel.z) / dt;
    pose_.speed = glm::length(velocity);
    const auto injury = playerLegInjury(player.injuryMovement);
    legInjury_ += glm::clamp(injury - legInjury_, -dt / .18f, dt / .18f);
    pose_.posture = player.posture;
    pose_.torsoYaw = approachYaw(pose_.torsoYaw, player.bodyYawDegrees, dt, 420.f);
    if (pose_.airborne)
        flight(dt, travel, player, ground.world);
    else
        advanceFeet(dt, velocity, player.bodyYawDegrees, ground);
    solveLegs(pose_.torsoYaw, dt, player, ground);
    lastYaw_ = player.bodyYawDegrees;
    previousVelocity_ = velocity;
    return true;
}

void PlayerLocomotion::flight(float dt, glm::vec3 travel, const FPSState& player,
                              const CollisionWorld& world) {
    matcher_ = {};
    inertia_.reset();
    turn_ = {};
    // On release the controller falls immediately. Start the free flight
    // from the visible limbs and draw the hands back clear of the face.
    if (!player.vault && result_.vaultSupport > 0) {
        if (pose_.vaultSupport == 0) {
            pose_.legs = result_.legs;
            pose_.gait = result_.gait;
            pose_.supports = result_.supports;
        }
        pose_.vaultSupport = std::max(0.f, result_.vaultSupport - dt / .19f);
        for (auto& support : pose_.supports)
            support.wrist -= 1.25f * dt * forward(result_.torsoYaw);
    } else pose_.vaultSupport = 0;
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
    auto motion = gaits_.airborne(unsupportedTime_, rising);
    if (!rising && !player.vault) {
        // Keep the jump and traversal clips, but don't reach out to brace for a fall.
        const auto rest = gaits_.sample(0, 0, elapsed_);
        for (int i=0; i<2; ++i) {
            motion.sides[i].arm = glm::slerp(pose_.gait.sides[i].arm,rest.sides[i].arm,.42f);
            motion.sides[i].forearm = glm::slerp(pose_.gait.sides[i].forearm,rest.sides[i].forearm,.42f);
        }
    }
    const float response = 1.f - std::exp(-14.f * dt);
    const float blend = rising ? 1.f : glm::smoothstep(.08f, .35f, unsupportedTime_);
    pose_.gait = blendGait(pose_.gait, motion, response * blend);
    if (player.vault && player.vault->climb) {
        // A climb finishes by standing up on supported feet. Settle into
        // stance here so the next grounded tick doesn't play a second landing.
        const float t = player.vault->progress;
        extend = glm::smoothstep(.65f, .84f, t);
        pose_.gait = blendGait(pose_.gait, gaits_.sample(0, 0, elapsed_), glm::smoothstep(.4f, .8f, t));
        if (extend == 1) unsupportedTime_ = 0;
    }
    const float yaw = pose_.torsoYaw;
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
    if (player.vault && player.vault->climb && player.vault->progress < .24f) {
        if (auto face = wallAhead(world, player.vault->start, player.bodyYawDegrees))
            limitWallStride(*face, player.bodyYawDegrees);
    }
}

void PlayerLocomotion::weightTransfer(PlayerGaitPose& gait, float dt) const {
    // Load the supporting leg during push-off. Tie the transfer to the
    // swing so that the hips are back over the feet by first contact.
    for (int i = 0; i < 2; ++i) {
        const auto& swing = swings_[i];
        if (!swing.opening) continue;
        const float t = std::min(1.f, swing.progress + dt / swing.duration);
        const float load = 4.f * t * (1.f - t);
        gait.sway += glm::vec2(.045f * sign(i), -.055f) * load;
    }
    if (brakeWeight_ == 0) return;
    // Absorb the stop at the knees and let both arms come forward a little
    // for balance. The physical hand targets are applied after this layer.
    gait.sway.y = glm::mix(gait.sway.y, -.15f, brakeWeight_);
    for (int i = 0; i < 2; ++i) {
        auto& limb = gait.sides[i];
        limb.arm = glm::angleAxis(-sign(i) * .14f * brakeWeight_, glm::vec3(0,0,1)) * limb.arm;
        limb.forearm = glm::angleAxis(-.24f * brakeWeight_, glm::vec3(1,0,0)) * limb.forearm;
    }
}

void PlayerLocomotion::sampleGait(float dt, float interval, glm::vec3 velocity) {
    const bool starting = gaitSpeed_ < .25f;
    gaitSpeed_ = glm::mix(gaitSpeed_, pose_.speed, 1.f - std::exp(-13.f * dt));
    if (pose_.speed > stepSpeed) {
        const float cyclesPerSecond = .5f / interval;
        auto& phase = pose_.stridePhase;
        phase += dt * cyclesPerSecond;
        // Synchronize to the next landing, even with both legs swinging at a
        // run. Limit corrections so a change of cadence cannot snap the arms.
        float remaining = 1.f, target = phase;
        for (int i = 0; i < 2; ++i) {
            const auto& swing = swings_[i];
            if (swing.duration == 0) continue;
            // A touchdown is visible on the first tick that reaches the target.
            const float ticks = std::ceil((1.f - swing.progress) * swing.duration / dt);
            const float time = (ticks - 1.f) * dt;
            if (time >= remaining) continue;
            remaining = time;
            target = i * .5f - time * cyclesPerSecond;
        }
        const float correction = std::remainder(target - phase, 1.f);
        // The shorter shuffle interval needs a faster correction when
        // both feet land close together during a reversal.
        const float maxCorrection = (.45f + std::abs(direction_.y)) * dt;
        phase = glm::fract(starting ? target : phase + std::clamp(correction, -maxCorrection, maxCorrection));
    }
    auto gait = gaits_.sample(gaitSpeed_, pose_.stridePhase, elapsed_, direction_, pose_.posture);
    const bool upright = pose_.posture == 0 && landingStrength_ == 0;
    if (selection_ != Selection::blended && upright && (gaitSpeed_ > stepSpeed || matcher_.transition().weight > 0)) {
        PlayerStepContacts contacts;
        for (int i = 0; i < 2; ++i) {
            if (pose_.legs[i].planted && swings_[i].duration == 0) contacts.support |= 1u << i;
            contacts.opening |= swings_[i].opening;
        }
        matcher_.apply(gait, gaits_, result_, root_, velocity, pose_.torsoYaw, pose_.stridePhase, contacts, dt);
    } else matcher_ = {};
    weightTransfer(gait, dt);
    if (pivotAge_ >= 0 && gaits_.applyPivot(gait, pivotAge_, pivotRight_)) {
        // Let the arms follow through as travel reverses, then catch
        // the new stride before the push-off ends. Don't delay the feet.
        const float response = glm::mix(1.f - std::exp(-21.f * dt), 1.f,
                                        glm::smoothstep(.14f, .32f, pivotAge_));
        for (int i = 0; i < 2; ++i) {
            auto& side = gait.sides[i];
            const auto& from = pose_.gait.sides[i];
            side.arm = glm::slerp(from.arm, side.arm, response);
            side.forearm = glm::slerp(from.forearm, side.forearm, response);
        }
        pivotAge_ += dt;
    } else pivotAge_ = -1;
    if (playsTurnClip()) {
        const auto& swing = swings_[1 - nextFoot_];
        if (swing.duration > 0)
            gaits_.applyTurn(gait, turn_, std::min(1.f, swing.progress + dt / swing.duration));
    }
    gait.lean(lean_ - direction_ * (.09f * brakeWeight_));
    if (selection_ == Selection::matched && upright) {
        // A cancelled stop or cut can change travel before its clip fades.
        const bool changing = turning_ || matcher_.transition().weight > 0 || pivotAge_ >= 0 || brakeWeight_ > .025f ||
                              glm::length(velocity - previousVelocity_) > 3.f * dt;
        inertia_.apply(gait, dt, changing);
    } else inertia_.reset();
    if (landingStrength_ > 0) {
        landingAge_ += dt;
        // Absorb the impact while the controller is already free to move.
        // Return to the live stride before the source's long settling tail.
        const float weight = landingStrength_ * (1.f - glm::smoothstep(.12f, .48f, landingAge_));
        auto landing = gaits_.landing(landingAge_ * 1.35f);
        for (int i=0; i<2; ++i) {
            landing.sides[i].arm = gait.sides[i].arm;
            landing.sides[i].forearm = gait.sides[i].forearm;
        }
        gait = blendGait(gait, landing, weight);
        const float response = glm::mix(1.f - std::exp(-20.f * dt), 1.f,
                                        glm::smoothstep(.07f, .16f, landingAge_));
        gait = blendGait(pose_.gait, gait, response);
        if (weight == 0) landingStrength_ = 0;
    }
    pose_.gait = gait;
}

void PlayerLocomotion::updateStance(float dt, glm::vec3 velocity, float facing, bool bothDown) {
    const float yaw = pose_.torsoYaw;
    const auto local = [yaw](glm::vec3 v) {
        return glm::vec2(glm::dot(v, forward(yaw)), glm::dot(v, side(yaw)));
    };
    const auto acceleration = local(velocity - previousVelocity_) / dt;
    const auto bank = glm::clamp(.011f * acceleration, -.16f, .16f);
    lean_ = glm::mix(lean_, bank, 1.f - std::exp(-9.f * dt));
    // Compare actual travel with the recent approach in world space. A
    // stationary camera turn, a gradual bend or a stop alone isn't a pivot.
    if (pose_.posture > 0) {
        approachVelocity_ = {};
        pivotAge_ = -1;
    } else {
        const float incoming = glm::length(approachVelocity_);
        if (pivotAge_ < 0 && incoming > 1.f && pose_.speed > stepSpeed &&
            glm::dot(velocity, approachVelocity_) < -.4f * pose_.speed * incoming) {
            // Brace on the planted leg, or the first to land during a run.
            if (pose_.legs[0].planted != pose_.legs[1].planted) {
                pivotRight_ = pose_.legs[1].planted;
            } else if (swings_[0].duration > 0 && swings_[1].duration > 0) {
                const auto remaining = [](const Swing& s) { return s.duration * (1.f - s.progress); };
                pivotRight_ = remaining(swings_[1]) < remaining(swings_[0]);
            } else {
                // With both feet down prefer the outside of a lateral cut.
                const float across = local(approachVelocity_).y;
                pivotRight_ = std::abs(across) > .5f ? across > 0 : nextFoot_ == 0;
            }
            pivotAge_ = 0;
            approachVelocity_ = {};
        }
        approachVelocity_ = glm::mix(approachVelocity_, velocity, 1.f - std::exp(-4.f * dt));
    }
    const float turn = difference(facing, stanceYaw_);
    if (pose_.speed > stepSpeed || pose_.posture > 0 || landingStrength_ > 0) turn_ = {};
    if (pose_.speed > stepSpeed) {
        turning_ = false;
        const auto travel = local(velocity) / pose_.speed;
        if (bothDown && glm::length(previousVelocity_) <= stepSpeed && std::abs(travel.y) > .3f)
            nextFoot_ = travel.y > 0 ? 1 : 0;
        direction_ = glm::mix(direction_, travel, gaitSpeed_ < .06f ? 1.f : 1.f - std::exp(-13.f * dt));
        // sin(2 * travel angle) peaks at diagonals and changes sign when
        // backing up. Pure sideways travel leaves feet and chest aligned.
        const float diagonal = 36.f * (2.f * direction_.x * direction_.y);
        stanceYaw_ = approachYaw(stanceYaw_, yaw + diagonal, dt, 300.f);
    } else if (bothDown && std::abs(difference(stanceYaw_, pose_.legs[0].foot.yawDegrees)) < 5.f &&
               std::abs(difference(stanceYaw_, pose_.legs[1].foot.yawDegrees)) < 5.f) {
        // Let the torso turn first. Follow a larger rotation in alternating pairs.
        turning_ = std::abs(turn) > (turning_ ? 5.f : 35.f);
        if (turning_) {
            // Reconsider the direction at double support. Let the first
            // foot open, then bring the trailing foot to the same heading.
            if (pose_.posture == 0 && landingStrength_ == 0 && pose_.legs[0].planted && pose_.legs[1].planted &&
                (turn_.step == turn_.steps || turn_.degrees * turn < 0 || std::abs(turn) < 15.f))
                turn_ = gaits_.matchTurn(turn, difference(facing, lastYaw_) / dt);
            const int pairs = std::max(1, (turn_.steps - turn_.step) / 2);
            const float limit = turn_.steps ? 60.f : 50.f;
            stanceYaw_ += std::clamp(turn / pairs, -limit, limit);
            nextFoot_ = turn > 0 ? 1 : 0;
        } else turn_ = {};
    }
    stanceYaw_ = std::remainder(stanceYaw_, 360.f);
}

std::optional<float> PlayerLocomotion::updateBraking(float dt, glm::vec3 velocity, float acceleration) {
    // Infer time to rest from solved travel, including on remote players.
    // Ignore small changes in speed and leave sharp reversals to the pivot.
    const bool braking = pose_.posture == 0 && !turning_ && pivotAge_ < 0 && acceleration < -2.f &&
                         glm::dot(previousVelocity_, velocity) >= 0;
    const float stopTime = braking ? pose_.speed / -acceleration : 0;
    const float load = braking ? glm::smoothstep(.5f, 4.f, glm::length(approachVelocity_)) *
                                 (1.f - glm::smoothstep(.15f, .95f, stopTime)) : 0;
    const float rate = load > brakeWeight_ ? 24.f : 10.f;
    brakeWeight_ = glm::mix(brakeWeight_, load, 1.f - std::exp(-rate * dt));
    if (brakeWeight_ < .0001f) brakeWeight_ = 0;
    if (!braking) return std::nullopt;

    // Bring the swinging foot down just after the body stops. Preserve
    // progress and leave the subsequent closing step at its own cadence.
    for (auto& swing : swings_) {
        const float remaining = 1.f - swing.progress;
        if (remaining * swing.duration > stopTime + .095f)
            swing.duration = (stopTime + .095f) / remaining;
    }
    return stopTime;
}

void PlayerLocomotion::advanceFeet(float dt, glm::vec3 velocity, float facing, PlayerGround ground) {
    const bool moving = pose_.speed > stepSpeed;
    const bool bothDown = swings_[0].duration == 0 && swings_[1].duration == 0;
    updateStance(dt, velocity, facing, bothDown);
    if (!moving && bothDown && gaitSpeed_ < .25f) firstStep_ = true;
    const float acceleration = (pose_.speed - glm::length(previousVelocity_)) / dt;
    const auto stopTime = updateBraking(dt, velocity, acceleration);
    // Time between opposite footfalls. Shorten contact at a run so that there
    // can be a flight phase without dragging a planted foot beyond leg reach.
    const auto right = side(stanceYaw_);
    const float across = moving ? glm::dot(velocity, right) : 0.f;
    const float lateral = std::abs(across);
    const float crouch = std::min(pose_.posture, 1.f);
    PlayerStride stride(pose_.speed, lateral, crouch);
    const auto* stair = ground.flightAt(root_);
    const auto slope = grade_.x * forward(pose_.pelvisYaw) - grade_.y * side(pose_.pelvisYaw);
    if (stair) fitStairStride(*stair, stride, velocity);
    else if (moving) {
        // Limit vertical travel per stride on a steep hill. Keep the
        // contact ratio so a walk still has a double-support phase.
        const float steep = std::abs(glm::dot(velocity, slope)) / pose_.speed;
        const float cadence = 1.f - .31f * glm::smoothstep(.15f, .70f, steep);
        stride.interval *= cadence;
        stride.contact *= cadence;
    }
    const auto [interval, contact, widen, shuffle] = stride;
    const auto landing = [&](int i, glm::vec3 aim) {
        auto target = ground.landing(aim, stanceYaw_);
        if (!stair || moving || !target || !pose_.legs[1 - i].planted) return target;
        // A sideways turn can need the adjacent tread. Use the same
        // clearance for planning and settling to avoid repeated lifts.
        const auto& other = pose_.legs[1 - i].foot;
        const auto outward = sign(i) * side(stanceYaw_ + .5f * difference(other.yawDegrees, stanceYaw_));
        const float gap = glm::dot(target->sole - other.sole, outward);
        if (gap < footClearance) {
            const auto wider = target->sole + outward * (footClearance + .01f - gap);
            if (auto step = ground.landing(wider, stanceYaw_)) return step;
        }
        return target;
    };
    // Open with the leading foot, close with the other. Widen the landing
    // stance by part of the sideways travel during support.
    const float inside = halfStance + widen - .5f * lateral * contact;
    float duration = 2.f * interval - contact;
    // A long walking swing would miss the next beat while accelerating
    // into a run. Bring the trailing foot through at the faster cadence.
    if (pose_.posture == 0 && acceleration > 3.f && pose_.speed > 1.5f)
        duration = std::min(duration, .26f);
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
            // A walking shuffle must finish transferring weight before the
            // trailing foot can come off the ground.
            if (!bothDown && pose_.speed <= 1.2f && gaitSpeed_ <= 1.2f) continue;
            // Release early when the hips catch up to the leading foot,
            // especially while accelerating out of a lateral reversal.
            const bool caught = shuffle > .25f && sign(i) * across > .1f &&
                                sign(i) * glm::dot(leg.foot.sole - root_, right) < inside - .025f;
            if (!caught) {
                if (!bothDown && contact >= interval && pose_.speed < 2.f) continue;
                // Wait for the leading foot to move clear on the first step.
                if (bothDown && stepWait_ <= 0 && gap < .012f && lateral > .1f) break;
                const bool trailing = glm::dot(offset, velocity) > 0;
                if (gap < .012f || (stepWait_ > 0 && (!trailing || gap < .34f - .10f * crouch))) continue;
            }
        } else {
            if (!bothDown) continue;
            if (std::abs(difference(stanceYaw_, leg.foot.yawDegrees)) < 5.f) {
                if (gap < .025f) continue;
                const auto support = landing(i, rest);
                if (!support || glm::distance(support->sole, leg.foot.sole) < .025f) continue;
            }
        }
        auto& swing = swings_[i];
        swing = {leg.foot};
        if (moving) {
            swing.opening = firstStep_ && bothDown && pose_.posture == 0 &&
                            pose_.speed < 1.65f && pivotAge_ < 0 && landingStrength_ == 0;
            swing.duration = swing.opening ? .195f : duration;
            // Carry the fractional frame so rounding cannot accumulate
            // into a skipped tread over a long flight.
            const float late = stair && !firstStep_ ? std::clamp(-stepWait_, 0.f, dt) : 0.f;
            stepWait_ = swing.opening ? swing.duration : interval - late;
            if (!stair && !swing.opening) {
                // Bring the good foot down sooner and leave it supporting
                // longer. Preserve tread timing, side shuffles and run flight.
                const float walk = (1.f - glm::smoothstep(2.25f, 4.f, pose_.speed)) *
                                   (1.f - shuffle) * (1.f - glm::smoothstep(.4f, 1.4f, pose_.posture));
                const float timing = 1.f + .14f * walk * (legInjury_[i] - legInjury_[1 - i]);
                swing.duration *= timing;
                stepWait_ *= timing;
            }
            firstStep_ = false;
        } else {
            if (turn_.step < turn_.steps) {
                ++turn_.step;
                swing.duration = turn_.stepTime;
            } else {
                swing.duration = turning_ || pose_.posture > 0 ? .175f :
                                 .115f + .06f * glm::smoothstep(0.f, .35f, gap);
            }
            stepWait_ = 0;
        }
        nextFoot_ = 1 - i;
        break;
    }

    sampleGait(dt, interval, velocity);
    const auto wall = pose_.posture == 0 && gaitSpeed_ > stepSpeed ?
                      wallAhead(ground.world, root_, facing) : std::nullopt;
    for (int i = 0; i < 2; ++i) {
        auto& swing = swings_[i];
        if (swing.duration == 0) continue;
        auto& leg = pose_.legs[i];
        const bool start = swing.progress == 0;
        swing.progress = std::min(1.f, swing.progress + dt / swing.duration);
        const float timeLeft = (1.f - swing.progress) * swing.duration;
        // Aim half a contact period ahead so the body passes over the locked foot.
        const auto rest = home(root_, stanceYaw_, i);
        float horizon = timeLeft + (swing.opening ? std::min(.115f, .5f * contact) : .5f * contact);
        // With constant braking the average speed to rest is half the
        // current speed. The measured velocity is from the preceding tick.
        if (stopTime) horizon = std::min(horizon, .5f * std::max(0.f, *stopTime - dt));
        auto predicted = rest + sign(i) * widen * right + velocity * horizon;
        if (stair && moving) {
            if (swing.opening && pose_.speed < .9f)
                predicted += (.9f - pose_.speed) * horizon * glm::normalize(velocity);
            const auto& support = pose_.legs[1 - i];
            const auto* lock = support.planted && pose_.speed < 1.4f ? &support.foot : nullptr;
            predicted = stairTarget(*stair, predicted, lock);
        }
        // Aim for the capsule's stopping point before filtering. Otherwise
        // a target behind the wall pulls the trailing foot past the body.
        if (wall) clearWall(predicted, *wall, FPSConfig{}.radius);
        // Filter changes in the target during swing. Near touchdown, let
        // a braking step finish instead of yanking the foot backwards.
        const float rate = stopTime || !moving ? 40.f * glm::smoothstep(0.f, .08f, timeLeft) : 25.f;
        const float response = start ? 1.f : 1.f - std::exp(-rate * dt);
        // Commit to one tread early in swing. Keep rechecking support
        // and release the target if a correction puts it beyond reach.
        auto reach = swing.aim - (rest + velocity * timeLeft);
        reach.y = 0;
        if (!stair || start || (swing.progress < .3f && !swing.opening) || glm::length(reach) > .45f)
            swing.aim = glm::mix(swing.aim, predicted, response);
        // Shift the bounded probe along the current grade, so a descending
        // target is visible before the last few frames of a long step.
        const float rise = std::clamp(glm::dot(swing.aim - root_, slope), -.26f, .26f);
        swing.aim.y = stair ? stair->rampHeight(stair->along(swing.aim)) : root_.y + rise;
        auto target = landing(i, swing.aim);
        if (!target && swing.progress == 1) target = landing(i, rest);
        auto goal = target.value_or(PlayerFootPose{swing.aim, up, stanceYaw_});
        if (!stair && !start && timeLeft > 0) {
            const float weight = std::max(response, dt / (timeLeft + dt));
            goal.sole = glm::mix(leg.landing.sole, goal.sole, weight);
        }
        leg.landing = goal;
        const float lateralStep = glm::dot(leg.landing.sole - swing.from.sole, right);
        const auto sideways = right * (lateralStep * swing.duration / (swing.duration + contact));
        leg.foot = swingPose(swing.from, leg.landing, swing.progress, pose_.gait.sides[i], sideways, stair != nullptr);
        leg.planted = swing.progress == 1 && target.has_value();
    }
    separateSwings(ground);
    for (int i = 0; i < 2; ++i) {
        const auto& swing = swings_[i];
        auto& leg = pose_.legs[i];
        if (swing.duration == 0 || leg.planted) continue;
        // Finish crossing the final riser even if the body is already
        // well onto the landing at a sprint.
        const auto* flight = stair ? stair : ground.flightAt(swing.from.sole);
        if (flight) stairSwing(*flight, leg.foot, swing.from, leg.landing, swing.progress);
        else ground.clearTerrain(leg.foot, swing.from, leg.landing);
    }
    if (wall) limitWallStride(*wall, facing);
    for (auto& swing : swings_) if (swing.progress == 1) swing = {};
}

void PlayerLocomotion::limitWallStride(const Contact& face, float yaw) {
    // At the last stride before a wall, the predicted ankle can be behind
    // the face even though the controller capsule stopped in front of it.
    // Shorten the swing through touchdown and ease out the opposing arm.
    const float weight = 1 - glm::smoothstep(.40f, .85f, glm::dot(face.point - root_, forward(yaw)));
    pose_.gait = blendGait(pose_.gait, gaits_.sample(0, 0, elapsed_), weight);
    for (int i = 0; i < 2; ++i) {
        auto& leg = pose_.legs[i];
        if (leg.planted && swings_[i].progress != 1) continue;
        clearWall(leg.foot.sole, face, .22f);
        if (leg.planted) leg.landing = leg.foot;
    }
}

void PlayerLocomotion::separateSwings(PlayerGround ground) {
    // In a sharp pivot the two swing arcs can intersect even when their
    // endpoints are clear. Apply the correction through the touchdown tick
    // so the foot cannot snap back across the other leg when it plants.
    const auto right = side(footHeading(pose_));
    const float gap = glm::dot(pose_.legs[1].foot.sole - pose_.legs[0].foot.sole, right);
    if (gap >= footClearance) return;
    const float total = swings_[0].progress + swings_[1].progress;
    for (int i = 0; i < 2; ++i) {
        const float progress = swings_[i].progress;
        if (progress == 0) continue; // Never move a previously locked sole.
        auto& leg = pose_.legs[i];
        const auto adjusted = leg.foot.sole + right * (sign(i) * (footClearance - gap) * progress / total);
        if (progress < 1)
            leg.foot.sole = adjusted;
        else if (const auto support = ground.landing(adjusted, leg.foot.yawDegrees)) {
            leg.foot = leg.landing = *support;
            leg.planted = true;
        }
    }
}

void PlayerLocomotion::solveLegs(float yaw, float dt, const FPSState& player, PlayerGround ground) {
    pose_.pelvisYaw = footHeading(pose_);
    pose_.torsoYaw = pose_.pelvisYaw + std::clamp(difference(yaw, pose_.pelvisYaw), -50.f, 50.f);
    const auto right = side(pose_.pelvisYaw);
    const float previousY = pose_.pelvis.y;
    pose_.pelvis = root_ + (hipHeight + pose_.gait.sway.y * .45f) * up
                        - right * (pose_.gait.sway.x * .7f);
    if (turning_ && (!turn_.steps || selection_ == Selection::blended) && !pose_.airborne) {
        // Transfer weight over the supporting foot during a turn in place.
        for (int i = 0; i < 2; ++i) {
            const float t = swings_[i].progress;
            pose_.pelvis -= 4.f * t * (1.f - t) * (sign(i) * .035f * right + .018f * up);
        }
    }
    const bool stairs = ground.flightAt(root_) != nullptr;
    balance(dt, player, stairs);
    if (!pose_.airborne) {
        const auto limp = playerLimp(legInjury_, pose_.stridePhase, gaitSpeed_, pose_.posture);
        pose_.pelvis += right * limp.shift - up * limp.dip;
        if (limp.lean != 0) pose_.gait.lean({0, limp.lean});
    }
    if (!pose_.airborne && !stairs) {
        for (int i = 0; i < 2; ++i) {
            const auto& leg = pose_.legs[i];
            const float descent = root_.y - leg.landing.sole.y;
            if (swings_[i].duration == 0 || descent < .01f) continue;
            const float settle = glm::smoothstep(.30f, .94f, swings_[i].progress);
            pose_.pelvis.y = std::min(pose_.pelvis.y, root_.y + hipHeight - settle * descent);
        }
    }
    const auto hipAxis = [](const PlayerLocomotionPose& pose) {
        return glm::mat3(-side(pose.pelvisYaw), up, forward(pose.pelvisYaw)) * glm::mat3_cast(pose.gait.hips)[0];
    };
    auto lateral = hipAxis(pose_);
    for (int i = 0; i < 2; ++i) {
        auto& leg = pose_.legs[i];
        leg.ankle = leg.foot.sole + ankleHeight * leg.foot.normal;
        const auto hip = -sign(i) * hipOffset * lateral;
        // Lower the visual pelvis where necessary to keep the support leg in reach.
        auto d = pose_.pelvis + hip - leg.ankle;
        d.y = 0;
        const float drop = std::sqrt(std::max(0.f, legReach * legReach - glm::dot(d, d)));
        pose_.pelvis.y = std::min(pose_.pelvis.y, leg.ankle.y + drop - hip.y);
    }
    // Ease the rise as the trailing foot unloads on stairs. Downward corrections
    // are constrained by leg reach, so must take effect immediately.
    if (!pose_.airborne && dt > 0 && pose_.pelvis.y > previousY)
        pose_.pelvis.y = glm::mix(previousY, pose_.pelvis.y, 1.f - std::exp(-19.f * dt));
    if (pose_.vaultSupport > 0) {
        // Fade the last bit of lag before the hands are free. The body
        // accelerates downward during release, even at a constant pose.
        const float lag = std::exp(-18.f * dt) * glm::smoothstep(0.f, .55f, pose_.vaultSupport);
        pose_.pelvis = glm::mix(pose_.pelvis, result_.pelvis, lag);
    }
    // A run has short intervals with both shoes off the ground. Keep
    // carrying continuously through those intervals. Release gradually
    // on a jump or when the arms take over support for a crawl.
    const float support = pose_.airborne ? 0.f : 1 - glm::smoothstep(1.f, 1.24f, pose_.posture);
    const float change = dt > 0 ? dt / .12f : 1.f;
    pose_.reachBalance += std::clamp(support - pose_.reachBalance, -change, change);
    if (player.vault || pose_.vaultSupport > 0) pose_.reachBalance = 0;
    result_ = pose_;
    if (const auto& path = player.vault; path && path->style() != PlayerVault::Style::tailgate) {
        if (path->climb) {
            for (int i = 0; i < 2; ++i) {
                const auto foot = home(path->landing, player.bodyYawDegrees, i);
                result_.legs[i].landing = ground.landing(foot, player.bodyYawDegrees)
                    .value_or(PlayerFootPose{foot, up, player.bodyYawDegrees});
            }
        }
        vault(*path);
    } else if (player.water.swimming) swim(dt);
    else if (pose_.posture > 0) crouch(std::min(pose_.posture, 1.f));
    if (pose_.posture > 1) {
        const auto supports = result_.supports;
        const float weight = result_.vaultSupport;
        crawl(dt, player, ground.world, pose_.posture - 1.f);
        if (player.vault && player.vault->style() == PlayerVault::Style::window) {
            for (int i = 0; i < 2; ++i) {
                auto& wrist = result_.supports[i].wrist;
                wrist = glm::mix(wrist,supports[i].wrist,weight);
            }
        }
    }
    else crawlPhase_ = crawlWeight_ = 0;
    if (!player.vault && player.grounded && pose_.posture < 1.f) {
        const auto& state = player.traversal;
        const auto facing = forward(player.bodyYawDegrees);
        const auto right = side(player.bodyYawDegrees);
        if (state.stepLift > .06f) {
            const auto raised = result_.legs[0].planted ? 1 : 0;
            auto& leg = result_.legs[raised];
            leg.foot.sole.y += .55f * state.stepLift;
            leg.ankle = leg.foot.sole + ankleHeight * leg.foot.normal;
            leg.planted = false;
        }
        if (state.sideways) {
            result_.torsoYaw += 68.f;
            result_.pelvisYaw += 48.f;
            result_.vaultSupport = 1;
            for (int i = 0; i < 2; ++i) {
                auto& palm = result_.supports[i];
                const auto chest = root_ + 1.22f*up;
                const auto from = chest - sign(i)*.19f*facing;
                const auto wall = ground.world.staticSurface(from,from + .44f*sign(i)*right);
                if (wall) palm = {wall->point + .055f*wall->normal,wall->normal};
                else palm.weight = 0;
            }
        } else if (state.landingBrace > 0) {
            const float brace = glm::smoothstep(0.f,.22f,state.landingBrace);
            for (auto& arm : result_.gait.sides) {
                arm.arm = glm::slerp(arm.arm,glm::angleAxis(-.82f,glm::vec3(1,0,0)),brace);
                arm.forearm = glm::slerp(arm.forearm,glm::angleAxis(-.43f,glm::vec3(1,0,0)),brace);
            }
        }
    }
    const bool adjusted = result_.posture > 0 || player.vault || result_.vaultSupport > 0;
    if (adjusted) lateral = hipAxis(result_);
    for (int i = 0; i < 2; ++i) {
        auto& leg = result_.legs[i];
        leg.hip = result_.pelvis - sign(i) * hipOffset * lateral;
        // A step down or a rapid turn can put a lowered target beyond reach.
        if (adjusted && glm::distance(leg.ankle, leg.hip) > legReach) {
            leg.ankle = leg.hip + legReach * glm::normalize(leg.ankle - leg.hip);
            leg.planted = false;
        }
        if (!leg.planted && adjusted) {
            leg.foot.sole = leg.ankle - leg.foot.normal * ankleHeight;
            if (result_.posture > 1) leg.landing = leg.foot;
        }
        const auto axis = leg.ankle - leg.hip;
        // A planted foot can still point down the old path during a pivot.
        // Limit inward knee rotation relative to the hips while it unloads.
        const float toe = sign(i) * difference(leg.foot.yawDegrees, result_.pelvisYaw);
        auto pole = forward(result_.pelvisYaw + sign(i) * std::clamp(toe, -4.f, 30.f));
        if (result_.posture > 0) {
            const auto outward = sign(i) * side(result_.pelvisYaw);
            pole += .34f * std::min(1.f, result_.posture) * outward;
            pole = glm::mix(pole, -sign(i) * lateral, glm::smoothstep(1.04f, 1.40f, result_.posture))
                   - .17f * up * glm::smoothstep(1.58f, 1.9f, result_.posture);
        }
        if (player.vault && player.vault->style() == PlayerVault::Style::ledge) {
            const float open = glm::smoothstep(0.f, .21f, player.vault->progress) *
                               (1 - glm::smoothstep(.49f, .72f, player.vault->progress));
            pole += open * .85f * sign(i) * side(result_.pelvisYaw);
        }
        const auto bend = glm::cross(axis, glm::cross(pole, axis));
        const float height = std::sqrt(std::max(0.f, segmentLength * segmentLength - .25f * glm::dot(axis, axis)));
        leg.knee = .5f * (leg.hip + leg.ankle) + height *
            (glm::dot(bend, bend) > 1e-8f ? glm::normalize(bend) : pole);
    }
}
} // namespace viewer
