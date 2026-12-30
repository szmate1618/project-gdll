#include "player_playback.hpp"
#include "player_fall.hpp"

#include <algorithm>
#include <cmath>

namespace multiplayer {
namespace {
constexpr double interval = 3; // Server ticks per 20 Hz snapshot.
constexpr double maxGap = 15; // Discard a quarter-second break in motion history.

const PlayerState* find(const Snapshot& frame, std::uint32_t id) {
    for (const auto& p : frame.players) if (p.id == id) return &p;
    return nullptr;
}

bool continuous(const PlayerState& before, const PlayerState& after, double ticks) {
    if (ticks > maxGap || before.vehicle != after.vehicle || before.seat != after.seat ||
        (before.health > 0) != (after.health > 0)) return false;
    if (before.physical || after.physical) return before.physical && after.physical;
    if (after.vehicle != noVehicle) return true;
    const auto& a = before.movement;
    const auto& b = after.movement;
    // A missing posture transition could otherwise create a prone vault.
    if (b.vault && a.posture > 1 && !b.vault->foldsFlat()) return false;
    // Keep an actual correction visible to the foot solver in a single
    // update. Spreading a teleport across plausible strides leaves stale feet.
    const float span = float(ticks / 60.);
    const auto delta = b.feet - a.feet;
    const float fall = std::max(std::abs(a.verticalVelocity), std::abs(b.verticalVelocity));
    const float carry = std::max(glm::length(a.vehicleCarry), glm::length(b.vehicleCarry));
    return glm::length(glm::vec2(delta.x,delta.z)) <= .4f + (9 + carry) * span &&
           std::abs(delta.y) <= .4f + std::max(9.f, fall) * span;
}

bool onFoot(const PlayerState& p) {
    return p.vehicle == noVehicle && p.health > 0 && p.movement.grounded && !p.movement.vault;
}

// Integrate the piecewise-linear path over a short symmetric window. A
// velocity change at the middle sample contributes (radius - distance)^2
// / (4 * radius) times the velocity difference. This preserves constant
// travel exactly and rounds a correction without adding a frame of lag.
glm::vec3 correction(const std::deque<Snapshot>& history, std::size_t middle, const PlayerState& p,
                     double tick, double lateEndpoint) {
    if (!middle || middle + 1 == history.size()) return {};
    const auto& a = history[middle-1];
    const auto& b = history[middle];
    const auto& c = history[middle+1];
    if (b.tick == lateEndpoint) return {};
    const double left = double(b.tick - a.tick), right = double(c.tick - b.tick);
    const double radius = std::min({interval, left, right});
    const double overlap = radius - std::abs(tick - b.tick);
    if (overlap <= 0) return {};
    const auto* previous = find(a, p.id);
    const auto* next = find(c, p.id);
    if (!previous || !next || !onFoot(p) || !onFoot(*previous) || !onFoot(*next) ||
        !continuous(*previous,p,left) || !continuous(p,*next,right)) return {};
    const auto incoming = (p.movement.feet - previous->movement.feet) / float(left);
    const auto outgoing = (next->movement.feet - p.movement.feet) / float(right);
    return (outgoing - incoming) * float(overlap * overlap / (4 * radius));
}

viewer::PlayerBodyPose interpolateArms(const PlayerState& before, const PlayerState& after, float t, double ticks) {
    const auto& a = before.melee;
    const auto& b = after.melee;
    auto pose = viewer::interpolatePlayerBodyPose(a,b,t);
    // Missing snapshots need the full buffered interval, since the extra
    // positions describe exactly the last three ticks.
    if (ticks != interval || !a.enabled || !b.enabled || glm::distance(a.eye,b.eye) > 2.f) return pose;
    const auto& path = after.punchSamples;
    for (int i = 0; i < 2; ++i) {
        if (!(path.hands & (1u << i))) continue;
        const auto fist = std::size_t(i ? viewer::PlayerBodyPart::rightFist : viewer::PlayerBodyPart::leftFist);
        for (auto part : {fist-1, fist}) {
            const auto at = [&](int step) {
                if (!step) return glm::vec3(a.parts[part][3]) - a.eye;
                if (step == 3) return glm::vec3(b.parts[part][3]) - b.eye;
                const auto& arm = path.between[step-1][i];
                return part == fist ? arm.fist : arm.forearm;
            };
            const int step = std::min(int(t * 3), 2);
            pose.parts[part][3] = glm::vec4(pose.eye + glm::mix(at(step), at(step+1), t * 3 - step), 1);
        }
    }
    return pose;
}

void interpolate(PlayerState& p, const PlayerState& before, float t, glm::vec3 shift, double ticks) {
    if (p.physical && before.physical)
        p.physical = std::make_shared<viewer::PhysicalPlayerPose>(
            viewer::interpolatePhysicalPose(*before.physical,*p.physical,t));
    auto& movement = p.movement;
    const auto& old = before.movement;
    movement.feet = glm::mix(old.feet, movement.feet, t) + shift;
    const auto turn = [t](float from, float to) {
        return std::remainder(from + t * std::remainder(to - from, 360.f), 360.f);
    };
    movement.bodyYawDegrees = turn(old.bodyYawDegrees, movement.bodyYawDegrees);
    p.yaw = turn(before.yaw, p.yaw);
    p.pitch = glm::mix(before.pitch, p.pitch, t);
    if (before.slot == p.slot && p.slot < 3) {
        p.firearm.raise = glm::mix(before.firearm.raise, p.firearm.raise, t);
        p.firearm.slope = glm::mix(before.firearm.slope, p.firearm.slope, t);
    }
    movement.verticalVelocity = glm::mix(old.verticalVelocity, movement.verticalVelocity, t);
    if (t < .5f) movement.grounded = old.grounded;
    if (!movement.vault && !movement.water.swimming) {
        movement.horizontalVelocity = glm::mix(old.horizontalVelocity, movement.horizontalVelocity, t);
        movement.vehicleCarry = glm::mix(old.vehicleCarry, movement.vehicleCarry, t);
    }
    movement.lean = glm::mix(old.lean, movement.lean, t);
    movement.posture = glm::mix(old.posture, movement.posture, t);
    if (p.vehicleClimb && before.vehicleClimb && p.vehicleClimb->route == before.vehicleClimb->route &&
        p.vehicleClimb->exiting == before.vehicleClimb->exiting)
        p.vehicleClimb->progress = glm::mix(before.vehicleClimb->progress,p.vehicleClimb->progress,t);
    if (p.vehicleStrike && before.vehicleStrike && p.vehicleStrike->pane == before.vehicleStrike->pane)
        p.vehicleStrike->progress = glm::mix(before.vehicleStrike->progress,p.vehicleStrike->progress,t);
    // A shimmy moves both grips with the hanging player.
    if (auto& path = movement.vault) {
        const auto& from = old.vault;
        if (from && from->hanging() && path->hanging()) {
            path->start = glm::mix(from->start, path->start, t);
            path->ledge = glm::mix(from->ledge, path->ledge, t);
            path->landing = glm::mix(from->landing, path->landing, t);
        } else if (from && from->start == path->start && from->landing == path->landing &&
            from->climb == path->climb && from->ledge == path->ledge)
            path->progress = glm::mix(from->progress, path->progress, t);
        else if (!from && old.grounded)
            path->progress *= t;
        movement.grounded = false;
    }
    if (p.kick.active() && before.kick.active() && before.shots == p.shots)
        p.kick.elapsed = glm::mix(before.kick.elapsed, p.kick.elapsed, t);
    p.melee = interpolateArms(before,p,t,ticks);
    if (p.melee.enabled) {
        p.melee.eye += shift;
        for (auto& part : p.melee.parts) part[3] += glm::vec4(shift, 0);
    }
    // Physical grips belong to the displayed object, independent of the
    // smoothed root. Only a prop without a replica needs a buffered point.
    if (p.grip && before.grip && p.grip->space == PlayerGrip::Space::World &&
        before.grip->space == PlayerGrip::Space::World &&
        glm::distance(p.grip->point, before.grip->point) < .5f)
        p.grip->point = glm::mix(before.grip->point, p.grip->point, t);
}
} // namespace

double PlayerPlayback::keepFrom() const { return tick_ - interval; }

void PlayerPlayback::advance(double target, double latest, double now) {
    const double elapsed = std::max(0., now - lastTime_);
    lastTime_ = std::max(lastTime_, now);
    if (!initialized_ || latest - tick_ > maxGap || elapsed > maxGap / 60.) {
        tick_ = target;
        lateEndpoint_ = -1;
        started_ = false;
        initialized_ = true;
    } else if (elapsed > 0 && (started_ || target > tick_)) {
        // Wait for the initial buffer to fill, then repay timing errors
        // gradually. A burst delivered at one timestamp spends no extra time.
        const double normal = 60 * elapsed;
        const double error = target - tick_ - normal;
        double step = normal + std::clamp(error * -std::expm1(-elapsed / .25), -.1 * normal, .15 * normal);
        if (!started_) step = std::min(step, target - tick_);
        started_ = true;

        // When a packet is late, use the final 50 ms of confirmed travel
        // over 100 ms. Integrating a linear deceleration in remaining time
        // makes the stop independent of the number of rendered frames.
        const double remaining = latest - tick_;
        if (step > remaining - interval) {
            const double coast = 2 * std::sqrt(interval * std::min(remaining, interval));
            const double left = std::max(0., coast - (step - std::max(0., remaining - interval)));
            tick_ = latest - left * left / (4 * interval);
        } else tick_ += step;
    }
    // Never retroactively round an endpoint already shown during starvation.
    if (latest - tick_ < interval) lateEndpoint_ = latest;
}

void PlayerPlayback::sample(const std::deque<Snapshot>& history, double targetTick, double now) {
    if (history.empty()) {
        *this = {};
        return;
    }
    const double first = double(history.front().tick), latest = double(history.back().tick);
    if (tick_ < first || tick_ > latest) initialized_ = false;
    advance(std::clamp(targetTick, first, latest), latest, now);
    std::size_t i = 0;
    while (i + 2 < history.size() && history[i+1].tick <= tick_) ++i;
    const auto& a = history[i];
    const auto& b = history.size() == 1 ? a : history[i + 1];
    players_ = b.players;
    const double ticks = double(b.tick - a.tick);
    if (ticks == 0) return;
    const float t = float(std::clamp((tick_ - a.tick) / ticks, 0., 1.));
    for (auto& p : players_) {
        const auto* before = find(a, p.id);
        if (!before || !continuous(*before,p,ticks)) continue;
        glm::vec3 shift{};
        if (onFoot(*before) && onFoot(p)) {
            shift = correction(history, i, *before, tick_, lateEndpoint_) +
                    correction(history, i+1, p, tick_, lateEndpoint_);
            // Do not smooth vertical steps across a curb or pull a player
            // more than a shoe width away from the buffered position.
            shift.y = 0;
            const float length = glm::length(shift);
            if (length > .10f) shift *= .10f / length;
        }
        interpolate(p, *before, t, shift, ticks);
    }
}
} // namespace multiplayer
