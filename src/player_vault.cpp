#include "fps_controller.hpp"
#include "collision_world.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

namespace viewer {
namespace {
using glm::vec3;
constexpr vec3 up{0, 1, 0};
constexpr float reach = .85f, maxHeight = .95f, maxDepth = .65f;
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
    const float distance = glm::length(travel);
    const float runUp = std::max(0.f, glm::length(horizontal(path.ledge - path.start)) - radius - .045f);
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

bool clear(const CollisionWorld& world, vec3 feet, float radius, float height) {
    for (const auto& c : world.contacts(feet, radius, height, 0, 0, ContactPolicy::player))
        if (c.depth > .0001f) return false;
    return true;
}
} // namespace

bool PlayerVault::valid() const {
    const auto travel = horizontal(landing - start);
    const float distance = glm::length(travel);
    if (!(distance > .4f && distance < 2.4f)) return false;
    const auto axis = travel / distance;
    const auto offset = horizontal(ledge - start);
    const float approach = glm::dot(offset, axis);
    return progress >= 0 && progress < 1 && approach > 0 && approach <= reach + .002f &&
        distance - approach > .4f && distance - approach < 1.55f &&
        glm::length(offset - approach * axis) < .005f &&
        ledge.y > start.y && ledge.y - start.y <= maxHeight &&
        std::abs(landing.y - start.y) <= maxLandingChange;
}

std::optional<PlayerVault> FPSController::planVault(const FPSInput& input, const CollisionWorld& world) const {
    // Run only on a fresh grounded jump. The client sends ordinary movement
    // intent, so prediction and authority each have to find a viable route.
    const float tuckHeight = config_.height - stanceHeight(PlayerStance::Crouched);
    if (posture_ != 0 || proneRequested_ || input.crouch || input.forward < .5f ||
        std::abs(input.right) > .35f || std::abs(lean_) > .05f || input.swingMovementScale < 1 ||
        config_.gravity <= 0 || verticalVelocity_ <= 0 || tuckHeight < .3f ||
        movementSpeed(input.run) < 1.f || groundNormal_.y < .96f) return {};
    const float angle = glm::radians(bodyYawDegrees_);
    const vec3 forward{std::cos(angle), 0, std::sin(angle)};
    const auto right = glm::cross(forward, up);
    const auto speed = glm::length(horizontalVelocity_);
    if (speed > .5f && glm::dot(horizontalVelocity_, glm::vec2(forward.x, forward.z)) < .8f * speed)
        return {};

    // Find both faces of one low static obstacle. A step, a slope or a deep
    // platform has no qualifying pair of opposing faces at this height.
    const auto probe = feet_ + (config_.stepHeight + .025f) * up;
    const auto near = world.staticSurface(probe, probe + reach * forward);
    if (!near || glm::dot(near->normal, forward) > -.95f) return {};
    const auto far = world.staticSurface(near->point + (maxDepth + .01f) * forward, near->point + .03f * forward);
    if (!far || glm::dot(far->normal, forward) < .95f) return {};
    const float depth = glm::distance(near->point, far->point);
    if (depth < .14f || depth > maxDepth) return {};

    // Check top support across the palm span and through the crossing.
    const float jumpRise = verticalVelocity_ * verticalVelocity_ / (2 * config_.gravity);
    const float ceiling = feet_.y + std::min(maxHeight, jumpRise + .25f);
    const auto top = [&](vec3 p) { return world.staticGroundAt(p.x, p.z, probe.y, ceiling); };
    const auto support = top(near->point + .06f * forward);
    if (!support) return {};
    for (float lateral : {-.21f, 0.f, .21f}) {
        for (float along : {.06f, .5f * depth, depth - .06f}) {
            const auto hit = top(near->point + along * forward + lateral * right);
            if (!hit || hit->normal.y < .98f || std::abs(hit->height - support->height) > .025f) return {};
        }
    }

    auto end = far->point + (config_.radius + .28f) * forward;
    const auto ground = [&](vec3 p) {
        return world.staticGroundAt(p.x, p.z, feet_.y - maxLandingChange, feet_.y + maxLandingChange);
    };
    const auto floor = ground(end);
    if (!floor || floor->normal.y < .96f || !walkable(floor->normal)) return {};
    for (const auto delta : {forward, -forward, right, -right}) {
        const auto hit = ground(end + .8f * config_.radius * delta);
        if (!hit || !walkable(hit->normal) || std::abs(hit->height - floor->height) > .065f) return {};
    }
    end.y = floor->height + (config_.radius + config_.skin) / floor->normal.y - config_.radius;
    PlayerVault path{feet_, {near->point.x, support->height, near->point.z}, end};
    if (!path.valid()) return {};
    for (int i = 1; i <= pathSamples; ++i) {
        const auto p = sample(path, float(i) / pathSamples, config_.radius, tuckHeight);
        if (!clear(world, p.feet, config_.radius, postureHeight(p.posture))) return {};
    }
    return path;
}

bool FPSController::advanceVault(float dt, const CollisionWorld& world) {
    auto& path = *vault_;
    const float duration = .62f + .12f * glm::length(horizontal(path.landing - path.start));
    const float next = std::min(1.f, path.progress + dt / duration);
    const int steps = std::max(1, int(std::ceil((next - path.progress) * pathSamples)));
    const float tuck = config_.height - stanceHeight(PlayerStance::Crouched);
    const auto previous = feet_;
    for (int i = 1; i <= steps; ++i) {
        const auto p = sample(path, glm::mix(path.progress, next, float(i) / steps), config_.radius, tuck);
        if (!clear(world, p.feet, config_.radius, postureHeight(p.posture))) {
            // A moving body entered the route. Drop from the last clear
            // position and let ordinary collision and gravity take over.
            vault_.reset();
            horizontalVelocity_ = {};
            verticalVelocity_ = 0;
            return false;
        }
        feet_ = p.feet;
        posture_ = p.posture;
    }
    // The final tick can be much shorter than dt. Use the curve's endpoint
    // tangent there so the exit speed doesn't depend on a fractional tick.
    const float exitSpeed = 2 * runOutDistance / ((1 - runOutStart) * duration);
    const auto velocity = next < 1 ? (feet_ - previous) / dt :
        glm::normalize(horizontal(path.landing - path.start)) * exitSpeed;
    horizontalVelocity_ = {velocity.x, velocity.z};
    verticalVelocity_ = velocity.y;
    stance_ = posture_ > 0 ? PlayerStance::Crouched : PlayerStance::Standing;
    path.progress = next;
    if (next == 1) {
        vault_.reset();
        snapToGround(world, .025f);
    }
    return true;
}
} // namespace viewer
