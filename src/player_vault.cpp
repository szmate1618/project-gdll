#include "fps_controller.hpp"
#include "collision_world.hpp"
#include "vehicle_layer.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

namespace viewer {
namespace {
using glm::vec3;
constexpr vec3 up{0, 1, 0};
constexpr float reach = .85f, maxHeight = .95f, maxDepth = .65f;
constexpr float minClimb = .55f, maxClimb = 1.55f, maxLedge = 2.25f;
constexpr float platformInset = .60f;
// Cross far enough for the trailing end of a prone body to clear the board.
constexpr float gateInset = 1.15f;
constexpr float maxLandingChange = .18f;
constexpr float runOutDistance = .24f, runOutStart = .60f;
constexpr int pathSamples = 72;
vec3 horizontal(vec3 v) { return {v.x, 0, v.z}; }

struct VaultSample {
    vec3 feet;
    float posture;
};

VaultSample sample(const PlayerVault& path, float t, float radius, float tuckHeight) {
    // Cover any open approach during the lift. Delay crossing the near face
    // until the capsule clears it, and keep moving through touchdown.
    const auto travel = horizontal(path.landing - path.start);
    if (path.style() == PlayerVault::Style::tailgate) {
        // The narrow opening only fits a prone torso. Fold before lifting
        // into the opening and stay flat until fully clear of the board.
        const float fold = glm::smoothstep(0.f,.22f,t) - glm::smoothstep(.78f,1.f,t);
        const float lift = glm::smoothstep(.06f,.33f,t);
        const float lower = glm::smoothstep(.67f,.94f,t);
        auto feet = path.start + travel * glm::smoothstep(.33f,.67f,t);
        feet.y = glm::mix(glm::mix(path.start.y,path.ledge.y+.02f,lift),path.landing.y,lower);
        return {feet,1.f+fold};
    }
    const float distance = glm::length(travel);
    const float runUp = std::max(0.f, glm::length(horizontal(path.ledge - path.start)) - radius - .045f);
    if (path.climb) {
        // Pull up outside the face, bring the tucked capsule over the lip,
        // then stand over the planted feet. The eye follows the same tuck.
        const bool ledge = path.style() == PlayerVault::Style::ledge;
        const float lift = ledge ? glm::smoothstep(PlayerVault::hangProgress, .60f, t) : glm::smoothstep(.08f, .51f, t);
        const float stand = glm::smoothstep(ledge ? .72f : .63f, 1.f, t);
        const float approach = glm::smoothstep(0.f, PlayerVault::hangProgress, t);
        const float along = runUp * approach + (distance - runUp) *
            (ledge ? glm::smoothstep(.55f, .87f, t) : glm::smoothstep(.44f, .84f, t));
        auto feet = path.start + travel * (along / distance);
        const float hold = ledge ? glm::mix(path.start.y, path.ledge.y - 1.50f, approach) : path.start.y;
        feet.y = glm::mix(hold, path.landing.y, lift) + .065f * lift * (1 - stand);
        const float tuck = std::min(1.f, (path.landing.y - path.start.y) / tuckHeight);
        return {feet, (path.fromWater ? 1.f : tuck * lift) * (1 - stand)};
    }
    const float approach = std::min(1.f, t / .52f);
    // Leave some forward velocity for the first stride on landing. Releasing
    // the input lets normal braking absorb that momentum.
    const float runOut = std::max(0.f, (t - runOutStart) / (1 - runOutStart));
    const float along = runUp * approach * (2 - approach) +
        (distance - runUp - runOutDistance) * glm::smoothstep(.24f, .76f, t) + runOutDistance * runOut * runOut;
    auto feet = glm::mix(path.start, path.landing, along / distance);
    const float lift = glm::smoothstep(0.f, .31f, t) * (1 - glm::smoothstep(.67f, 1.f, t));
    const float rise = path.ledge.y + .07f - feet.y;
    feet.y += lift * (rise + .09f * std::sin(glm::pi<float>() * t));
    // Fold the legs under the torso. The camera follows the smaller rise
    // of the head, using the same continuous height as ordinary crouching.
    return {feet, lift * std::clamp(.83f * rise / tuckHeight, 0.f, 1.f)};
}

} // namespace

bool FPSController::vaultPoseClear(const CollisionWorld& world, vec3 feet, float posture) const {
    for (const auto& c : contactsAt(feet, posture, world))
        if (c.depth > .0001f) return false;
    return true;
}

PlayerVault::Style PlayerVault::style() const {
    const float rise = ledge.y - start.y;
    if (climb && ledge.y - landing.y > .5f) return Style::tailgate;
    if (climb) return rise > maxClimb ? Style::ledge : Style::climb;
    return rise < .55f ? Style::hurdle : rise < .72f ? Style::speed : Style::twoHand;
}

bool PlayerVault::valid() const {
    if (fromWater && (!climb || style() == Style::tailgate)) return false;
    const auto travel = horizontal(landing - start);
    const float distance = glm::length(travel);
    if (!(distance > .4f && distance < 2.4f)) return false;
    const auto axis = travel / distance;
    const auto offset = horizontal(ledge - start);
    const float approach = glm::dot(offset, axis);
    if (!(progress >= 0 && progress < 1 && approach > 0 && approach <= reach + .002f &&
          glm::length(offset - approach * axis) < .005f)) return false;
    const float rise = ledge.y - start.y;
    const float beyond = distance - approach;
    if (style() == Style::tailgate) {
        const float drop = ledge.y - landing.y;
        return std::abs(beyond - gateInset) < .005f && rise >= minClimb && rise <= 2.45f &&
               drop >= minClimb && drop <= 2.45f && std::min(rise,drop) <= 1.1f;
    }
    if (climb)
        return rise >= minClimb && rise <= maxLedge && std::abs(beyond - platformInset) < .005f &&
            std::abs(landing.y - ledge.y) <= .045f;
    return beyond > .4f && beyond < 1.55f && rise > 0 && rise <= maxHeight &&
           std::abs(landing.y - start.y) <= maxLandingChange;
}

std::optional<PlayerVault> FPSController::planVault(const FPSInput& input, const CollisionWorld& world,
                                                    float jumpVelocity, bool allowClimb) const {
    // Prediction and authority each find a route from ordinary movement input.
    const float tuckHeight = config_.height - stanceHeight(PlayerStance::Crouched);
    if (proneRequested_ || input.forward < .5f ||
        std::abs(input.right) > .35f || std::abs(lean_) > .05f || input.swingMovementScale < 1 ||
        config_.gravity <= 0 || jumpVelocity <= 0 || tuckHeight < .3f ||
        movementSpeed(input.run) < 1.f || groundNormal_.y < .96f) return {};
    const float angle = glm::radians(bodyYawDegrees_);
    const vec3 forward{std::cos(angle), 0, std::sin(angle)};
    if (!water_.swimming && input.crouch && posture_ == 1 && allowClimb && world.vehicles()) {
        const auto gate = world.vehicles()->tailgate(feet_, forward, reach);
        if (!gate || gate->y - feet_.y > jumpVelocity * jumpVelocity / (2 * config_.gravity) + 1.7f) return {};
        auto end = *gate + gateInset * forward;
        const auto floor = world.walkingGroundAt(end.x, end.z, gate->y-2.45f, gate->y-minClimb);
        if (!floor || !walkable(floor->normal)) return {};
        end.y = floor->height + (config_.radius + config_.skin) / floor->normal.y - config_.radius;
        PlayerVault path{feet_, *gate, end, 0, true};
        if (path.valid() && vaultClear(path, world)) return path;
        return {};
    }
    if ((posture_ != 0 && !water_.swimming) || input.crouch) return {};
    const auto right = glm::cross(forward, up);
    const auto speed = glm::length(horizontalVelocity_);
    if (speed > .5f && glm::dot(horizontalVelocity_, glm::vec2(forward.x, forward.z)) < .8f * speed)
        return {};

    // A close opposing face identifies a thin barrier. Require an explicit
    // jump and a continuous, deep top to finish on a platform instead.
    const auto probe = feet_ + (config_.stepHeight + .025f) * up;
    const auto near = world.staticSurface(probe, probe + reach * forward);
    if (!near || glm::dot(near->normal, forward) > -.95f) return {};
    const auto far = world.staticSurface(near->point + (maxDepth + .01f) * forward, near->point + .03f * forward);
    const bool climb = !far;
    if ((climb && !allowClimb) || (!climb && water_.swimming)) return {};
    const float depth = climb ? platformInset + config_.radius + .10f : glm::distance(near->point, far->point);
    if (!climb && (glm::dot(far->normal, forward) < .95f || depth < .14f || depth > maxDepth)) return {};

    // Check top support across the palm span and through the crossing.
    const float jumpRise = jumpVelocity * jumpVelocity / (2 * config_.gravity);
    const float climbLimit = std::min(maxClimb, jumpRise + .85f);
    const float grabLimit = input.run ? std::min(maxLedge, jumpRise + 1.53f) : climbLimit;
    const float ceiling = feet_.y + (climb ? grabLimit : std::min(maxHeight, jumpRise + .25f));
    const auto top = [&](vec3 p) { return world.staticGroundAt(p.x, p.z, probe.y, ceiling); };
    const auto support = top(near->point + .06f * forward);
    if (!support) return {};
    if (climb) {
        // A running grab cannot bypass the equipment limit on a low climb.
        const float rise = support->height - feet_.y;
        if (rise <= maxClimb && rise > climbLimit) return {};
        // Don't pair a short wall with an unrelated shelf above it.
        auto lip = near->point;
        lip.y = support->height - .04f;
        const auto face = world.staticSurface(lip - .08f * forward, lip + .08f * forward);
        if (!face || glm::distance(lip, face->point) > .025f || glm::dot(face->normal, forward) > -.95f)
            return {};
    }
    const int intervals = climb ? 6 : 2;
    for (float lateral : {-.21f, 0.f, .21f}) {
        for (int i = 0; i <= intervals; ++i) {
            const float along = glm::mix(.06f, depth - .06f, float(i) / intervals);
            const auto hit = top(near->point + along * forward + lateral * right);
            if (!hit || hit->normal.y < .98f || std::abs(hit->height - support->height) > .025f) return {};
        }
    }

    auto end = climb ? near->point + platformInset * forward : far->point + (config_.radius + .28f) * forward;
    const auto ground = [&](vec3 p) {
        if (climb) return top(p);
        return world.staticGroundAt(p.x, p.z, feet_.y - maxLandingChange, feet_.y + maxLandingChange);
    };
    const auto floor = ground(end);
    if (!floor || floor->normal.y < .96f || !walkable(floor->normal)) return {};
    for (const auto delta : {forward, -forward, right, -right}) {
        const auto hit = ground(end + .8f * config_.radius * delta);
        if (!hit || !walkable(hit->normal) || std::abs(hit->height - floor->height) > .065f) return {};
    }
    end.y = floor->height + (config_.radius + config_.skin) / floor->normal.y - config_.radius;
    PlayerVault path{feet_, {near->point.x, support->height, near->point.z}, end, 0, climb, water_.swimming};
    if (!path.valid()) return {};
    if (!vaultClear(path, world)) return {};
    return path;
}

bool FPSController::vaultClear(const PlayerVault& path, const CollisionWorld& world) const {
    const float tuck = config_.height - stanceHeight(PlayerStance::Crouched);
    for (int i = int(path.progress * pathSamples) + 1; i <= pathSamples; ++i) {
        const auto p = sample(path, float(i) / pathSamples, config_.radius, tuck);
        if (!vaultPoseClear(world, p.feet, p.posture)) return false;
    }
    return true;
}

bool FPSController::advanceVault(float dt, const CollisionWorld& world, const FPSInput& input, bool jump) {
    auto& path = *vault_;
    const auto release = [&] {
        vault_.reset();
        horizontalVelocity_ = {};
        verticalVelocity_ = 0;
        return false;
    };
    if (path.hanging()) {
        if (input.crouch || input.forward < -.5f || !vaultPoseClear(world, feet_, posture_))
            return release();
        // A fresh jump is required. If the landing filled up while hanging,
        // keep the grip and let the player retry or drop.
        if (!jump || !vaultClear(path, world)) return true;
    }
    const auto style = path.style();
    const float crossing = style == PlayerVault::Style::hurdle ? .46f :
                           style == PlayerVault::Style::speed ? .54f : .62f;
    const float duration = style == PlayerVault::Style::tailgate ? 2.2f :
        style == PlayerVault::Style::ledge ? 1.95f :
        path.climb ? .93f + .30f * (path.ledge.y - path.start.y) :
        crossing + .12f * glm::length(horizontal(path.landing - path.start));
    const float end = style == PlayerVault::Style::ledge && path.progress < PlayerVault::hangProgress
        ? PlayerVault::hangProgress : 1.f;
    const float next = std::min(end, path.progress + dt / duration);
    const int steps = std::max(1, int(std::ceil((next - path.progress) * pathSamples)));
    const float tuck = config_.height - stanceHeight(PlayerStance::Crouched);
    const auto previous = feet_;
    for (int i = 1; i <= steps; ++i) {
        const auto p = sample(path, glm::mix(path.progress, next, float(i) / steps), config_.radius, tuck);
        if (!vaultPoseClear(world, p.feet, p.posture)) {
            // A moving body entered the route. Drop from the last clear
            // position and let ordinary collision and gravity take over.
            return release();
        }
        feet_ = p.feet;
        posture_ = p.posture;
    }
    // The final tick can be much shorter than dt. Use the curve's endpoint
    // tangent there so the exit speed doesn't depend on a fractional tick.
    const float exitSpeed = path.climb ? 0 : 2 * runOutDistance / ((1 - runOutStart) * duration);
    const auto velocity = next < 1 ? (feet_ - previous) / dt :
        glm::normalize(horizontal(path.landing - path.start)) * exitSpeed;
    horizontalVelocity_ = {velocity.x, velocity.z};
    verticalVelocity_ = velocity.y;
    stance_ = posture_ > 1 ? PlayerStance::Prone : posture_ > 0 ? PlayerStance::Crouched : PlayerStance::Standing;
    path.progress = next;
    if (path.hanging()) {
        horizontalVelocity_ = {};
        verticalVelocity_ = 0;
    }
    if (next == 1) {
        vault_.reset();
        snapToGround(world, .025f);
    }
    return true;
}
} // namespace viewer
