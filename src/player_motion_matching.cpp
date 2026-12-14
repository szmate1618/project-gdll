#include "player_motion_matching.hpp"

#include "player_locomotion.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {
PlayerStride::PlayerStride(float speed, float lateralSpeed, float crouch) {
    shuffle = glm::smoothstep(.1f, .9f, lateralSpeed / std::max(.1f, speed));
    const float cadence = glm::smoothstep(0.f, 5.f, speed);
    interval = glm::mix(glm::mix(.42f, .22f, cadence), glm::mix(.28f, .165f, cadence), shuffle)
               * (1.f - .24f * crouch);
    contact = std::min({1.12f * interval, .66f / std::max(.1f, speed), .30f / std::max(.1f, lateralSpeed)});
    widen = .4f * lateralSpeed * contact;
}

namespace {
constexpr float searchInterval = .1f;
glm::vec2 rightOf(glm::vec2 direction) { return {-direction.y, direction.x}; }
glm::vec2 heading(float angle) { return {std::cos(angle), std::sin(angle)}; }

// Two future root positions and facing vectors. Bend travel with the
// facing, cap acceleration prediction and never extrapolate past a stop.
std::array<glm::vec4, 2> trajectory(glm::vec2 velocity, float acceleration, float turnRate) {
    const float speed = glm::length(velocity);
    const auto sample = [&](float time) {
        const float reach = std::min(time, .2f);
        const float t = acceleration < 0 ? std::min(reach, speed / -acceleration) : reach;
        const float distance = speed * time + acceleration * t * (time - .5f * t);
        const float turn = turnRate * time;
        const auto mid = heading(.5f * turn);
        const auto travel = mid.x * velocity + mid.y * rightOf(velocity);
        return glm::vec4(travel * (distance / std::max(.01f, speed)), heading(turn));
    };
    return {sample(.16f), sample(.36f)};
}

// The joint keys contain vertical motion and contact markers. Reconstruct
// horizontal foot travel on a level stride, with a fixed sole during support.
struct ReferencePose {
    glm::vec3 hip;
    std::array<glm::vec3, 2> feet;
    std::array<bool, 2> planted;
};
ReferencePose reference(const PlayerGaits& clips, glm::vec2 velocity, float phase,
                        const PlayerStride& stride, glm::vec2 right) {
    const float speed = glm::length(velocity);
    const auto gait = clips.sample(speed, phase, 0, velocity / speed);
    ReferencePose pose;
    pose.hip = glm::vec3(-.7f * gait.sway.x * right, .45f * gait.sway.y);
    const float cycle = 2 * stride.interval;
    const float duration = cycle - stride.contact;
    for (int i = 0; i < 2; ++i) {
        const float age = glm::fract(phase - .5f * i) * cycle;
        const float t = std::max(0.f, (age - stride.contact) / duration);
        const float s = glm::smoothstep(0.f, 1.f, t);
        const auto offset = (i ? 1.f : -1.f) * (PlayerStride::halfStance + stride.widen) * right;
        const auto along = velocity * (.5f * stride.contact - age + cycle * s);
        const auto lateral = (t - s) * duration * glm::dot(velocity, right) * right;
        const float lift = 4.f * t * (1.f - t) * (.08f + .54f * gait.sides[i].lift);
        pose.feet[i] = glm::vec3(offset + along + lateral, lift);
        pose.planted[i] = age < stride.contact;
    }
    return pose;
}

float squared(glm::vec3 v) { return glm::dot(v, v); }
float poseCost(const PlayerMotionFeatures& query, const PlayerMotionFeatures& ref) {
    // Scale metres separately from m/s. A foot crossing the other leg
    // or loading the wrong side should outweigh small velocity differences.
    float cost = .12f * squared(query.hipVelocity - ref.hipVelocity);
    for (int i = 0; i < 2; ++i) {
        const auto& a = query.feet[i];
        const auto& b = ref.feet[i];
        cost += 5.f * squared(a.position - b.position) + .022f * squared(a.velocity - b.velocity);
        if (a.planted != b.planted) cost += .25f;
    }
    return cost;
}

PlayerGaitPose sampleMatch(const PlayerGaits& clips, const PlayerMotionMatch& match,
                           const PlayerGaitPose& base, float phase) {
    const float speed = glm::length(match.velocity);
    if (speed == 0) return base;
    // Return to the exact contact phase at both strikes.
    const float offset = std::clamp(match.phaseOffset, -.04f, .04f) *
                         std::abs(std::sin(phase * glm::two_pi<float>()));
    auto gait = clips.sample(speed, phase + offset, 0, match.velocity / speed);
    if (match.turnRate != 0) {
        // Lead the turn with the shoulders and bank into the curved path.
        gait.chest = glm::angleAxis(-.065f * match.turnRate, glm::vec3(0,1,0)) * gait.chest;
        gait.lean({0, .03f * match.turnRate});
    }
    return gait;
}

// Two fast counter-swings can reinforce one another during a crossfade.
// Bound rotation relative to the facing before pivot and hand adjustments.
glm::quat follow(glm::quat previous, glm::quat target, float maxAngle) {
    const float cosine = std::abs(glm::dot(previous, target));
    if (cosine >= std::cos(maxAngle * .5f)) return target;
    return glm::slerp(previous, target, maxAngle / (2.f * std::acos(cosine)));
}
} // namespace

void PlayerMotionIndex::build(const PlayerGaits& clips) {
    const auto add = [&](glm::vec2 velocity, float turnRate = 0.f) {
        auto& track = tracks_.emplace_back();
        track.velocity = velocity;
        track.turnRate = turnRate;
        track.trajectory = trajectory(velocity, 0, turnRate);
        const auto direction = glm::normalize(velocity);
        const auto right = rightOf(heading(glm::radians(72.f * direction.x * direction.y)));
        const PlayerStride stride(glm::length(velocity), std::abs(glm::dot(velocity, right)), 0);
        const float count = float(track.frames.size());
        const float dt = 2 * stride.interval / count;
        std::array<ReferencePose, samples> poses;
        for (std::size_t k = 0; k < poses.size(); ++k)
            poses[k] = reference(clips, velocity, k / count, stride, right);
        for (std::size_t k = 0; k < poses.size(); ++k) {
            const auto& a = poses[(k + poses.size() - 1) % poses.size()];
            const auto& b = poses[k];
            const auto& c = poses[(k + 1) % poses.size()];
            const auto drift = [&](glm::vec3 p) {
                return glm::vec3(velocity + turnRate * rightOf(glm::vec2(p)), 0);
            };
            auto& frame = track.frames[k];
            frame.hipVelocity = drift(b.hip) + (c.hip - a.hip) / (2 * dt);
            for (int i = 0; i < 2; ++i) {
                const auto v = b.planted[i] ? glm::vec3(0) : drift(b.feet[i]) + (c.feet[i] - a.feet[i]) / (2 * dt);
                frame.feet[i] = {b.feet[i], v, b.planted[i]};
            }
        }
    };
    for (float speed : {1.15f, 2.f, 3.f, 4.5f, 6.f}) {
        add({speed, 0});
        for (float side : {-1.f, 1.f}) {
            add({speed, 0}, side * glm::radians(120.f));
            add(speed * glm::normalize(glm::vec2(1, side)));
        }
    }
    for (float speed : {1.15f, 2.4f, 3.5f}) {
        add({-speed, 0});
        for (float side : {-1.f, 1.f}) {
            add({0, side * speed});
            add(speed * glm::normalize(glm::vec2(-1, side)));
        }
    }
}

PlayerMotionMatch PlayerMotionIndex::search(const PlayerMotionQuery& query, const PlayerMotionMatch& current,
                                            PlayerMatchDiagnostics* diagnostics) const {
    if (diagnostics) *diagnostics = {};
    const auto path = trajectory(query.velocity, query.acceleration, query.turnRate);
    PlayerMotionMatch best;
    float minimum = std::numeric_limits<float>::max();
    for (const auto& track : tracks_) {
        const auto near = path[0] - track.trajectory[0];
        const auto far = path[1] - track.trajectory[1];
        const float pathCost = 6.f * glm::dot(near, near) + 3.f * glm::dot(far, far);
        const bool continuing = current.velocity == track.velocity && current.turnRate == track.turnRate;
        const float switchCost = continuing ? 0.f : .24f;
        if (pathCost + switchCost >= minimum) continue;
        for (std::size_t k = 0; k < track.frames.size(); ++k) {
            const float phase = float(k) / track.frames.size();
            const float delta = std::remainder(phase - query.phase, 1.f);
            if (std::abs(delta) > .12f) continue;
            const float shift = continuing ? delta - current.phaseOffset : delta;
            const float pose = poseCost(query.pose, track.frames[k]);
            const float phaseCost = 100.f * delta * delta + 35.f * shift * shift;
            const float total = pathCost + switchCost + pose + phaseCost;
            if (total >= minimum) continue;
            minimum = total;
            best = {track.velocity, track.turnRate, delta};
            if (diagnostics)
                *diagnostics = {path, track.trajectory, best, int(k), pathCost, pose, phaseCost, switchCost};
        }
    }
    return best;
}

void PlayerMotionMatcher::apply(PlayerGaitPose& gait, const PlayerGaits& clips, const PlayerLocomotionPose& previous,
                                glm::vec3 root, glm::vec3 velocity, float yaw, float phase,
                                PlayerStepContacts contacts, float dt) {
    const auto facing = heading(glm::radians(yaw));
    const auto local = [facing](glm::vec3 p) {
        const glm::vec2 flat(p.x, p.z);
        return glm::vec3(glm::dot(flat, facing), glm::dot(flat, rightOf(facing)), p.y);
    };
    const auto travel = glm::vec2(local(velocity));
    const float speed = glm::length(velocity);
    const float response = 1.f - std::exp(-15.f * dt);
    acceleration_ = glm::mix(acceleration_, std::clamp((speed - previous.speed) / dt, -20.f, 10.f), response);
    const float turn = lastDt_ > 0 ? glm::radians(std::remainder(previous.torsoYaw - lastYaw_, 360.f)) / lastDt_ : 0;
    turnRate_ = glm::mix(turnRate_, std::clamp(turn, -3.f, 3.f), response);
    if (lastDt_ > 0 && elapsed_ >= searchInterval) {
        elapsed_ = std::fmod(elapsed_, searchInterval);
        PlayerMotionQuery query;
        query.velocity = travel;
        query.acceleration = acceleration_;
        query.turnRate = turnRate_;
        query.phase = previous.stridePhase;
        query.pose.hipVelocity = local(previous.pelvis - pelvis_) / lastDt_;
        for (int i = 0; i < 2; ++i) {
            const auto& leg = previous.legs[i];
            query.pose.feet[i] = {local(leg.foot.sole - root_), local(leg.foot.sole - soles_[i]) / lastDt_,
                                  leg.planted};
        }
        from_ = to_;
        to_ = clips.motionIndex().search(query, to_, &diagnostics_);
        // A matched entry can start partway through a swing. On continuation
        // settle back onto the step clock rather than re-seeking every tick.
        if (to_.sameTrack(from_)) to_.phaseOffset = 0;
    }
    root_ = root;
    lastYaw_ = previous.torsoYaw;
    pelvis_ = previous.pelvis;
    for (int i = 0; i < 2; ++i) soles_[i] = previous.legs[i].foot.sole;
    elapsed_ = lastDt_ > 0 ? elapsed_ + dt : searchInterval;
    auto match = sampleMatch(clips, to_, gait, phase);
    if (!from_.sameTrack(to_) || from_.phaseOffset != to_.phaseOffset)
        match = blendGait(sampleMatch(clips, from_, gait, phase), match, glm::smoothstep(0.f, searchInterval, elapsed_));
    gait = blendGait(gait, match, .8f * glm::smoothstep(.1f, 2.5f, speed));
    if (lastDt_ > 0) clips.applyTransition(gait, transition_, velocity_, travel, contacts, dt);
    velocity_ = travel;
    const auto chest = gait.hips * gait.chest;
    for (int i = 0; i < 2; ++i) {
        auto& side = gait.sides[i];
        auto arm = chest * side.arm;
        auto forearm = arm * side.forearm;
        if (lastDt_ > 0) {
            arm = follow(arms_[i], arm, 11.f * dt);
            forearm = follow(forearms_[i], forearm, 11.f * dt);
            side.arm = glm::inverse(chest) * arm;
            side.forearm = glm::inverse(arm) * forearm;
        }
        arms_[i] = arm;
        forearms_[i] = forearm;
    }
    lastDt_ = dt;
}
} // namespace viewer
