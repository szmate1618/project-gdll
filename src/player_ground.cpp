#include "player_ground.hpp"

#include "collision_world.hpp"
#include "player_motion_matching.hpp"
#include "stair_geometry.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
constexpr glm::vec3 up{0, 1, 0};

const StairFlight* nearby(const std::vector<StairFlight>* flights, glm::vec3 p, float margin, float tolerance) {
    if (!flights) return nullptr;
    for (const auto& flight : *flights) {
        const float d = flight.along(p);
        if (d < -margin || d > flight.run + margin ||
            std::abs(glm::dot(p - flight.bottom, flight.right)) > flight.halfWidth) continue;
        if (std::abs(p.y - flight.rampHeight(d)) < tolerance) return &flight;
    }
    return nullptr;
}

// Project the sole (20 cm ahead, 7 cm behind, 10 cm wide) onto the
// uphill axis. The forward edge must stay clear of the higher riser.
// On a shallow tread allow the downhill edge to overhang the nosing.
float uphillExtent(const StairFlight& flight, glm::vec3 facing) {
    const float f = glm::dot(facing, flight.uphill);
    return std::max(.20f * f, -.07f * f) + .05f * std::abs(glm::dot(facing, flight.right));
}

float ankleDistance(const StairFlight& flight, float d, glm::vec3 facing) {
    const float front = uphillExtent(flight, facing) + .012f;
    const float back = uphillExtent(flight, -facing) + .008f;
    const float centre = d + .5f * (front - back);
    if (centre < 0) return std::min(d, -front);
    if (centre >= flight.run) return std::max(d, flight.run + back);
    const float start = std::floor(centre / flight.depth) * flight.depth;
    const float end = start + std::max(.01f, flight.depth - front);
    return std::clamp(d, std::min(end, start + back), end);
}
} // namespace

// Keep support local to the player's floor, including on the approach to a step.
std::optional<PlayerFootPose> PlayerGround::landing(glm::vec3 point, float yaw) const {
    const float angle = glm::radians(yaw);
    const glm::vec3 axis(std::cos(angle), 0, std::sin(angle));
    // Predict on the matching ramp, including a fast stride beyond the
    // normal step-up range. Confirm the physical plane before snapping.
    if (const auto* stair = nearby(stairs, point, .24f, .25f)) {
        const float distance = stair->along(point);
        const float y = stair->rampHeight(distance);
        const auto ramp = world.walkingGroundAt(point.x, point.z, y - .025f, y + .025f);
        if (ramp && (distance <= .025f || distance >= stair->run - .025f || ramp->normal.y < .999f)) {
            const float target = ankleDistance(*stair, distance, axis);
            point += (target - distance) * stair->uphill;
            point.y = stair->treadHeight(target);
            return PlayerFootPose{point, up, yaw};
        }
    }
    const float minimum = point.y - .34f, maximum = point.y + .31f;
    const auto hit = world.walkingGroundAt(point.x, point.z, minimum, maximum);
    if (!hit || hit->normal.y < .7071f) return std::nullopt;
    point.y = hit->height;
    // The ankle can be over a valid tread while the toes are inside the next
    // riser. Back up on this same surface until the whole forefoot fits.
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

const StairFlight* PlayerGround::flightAt(glm::vec3 root) const {
    return nearby(stairs, root, .75f, .18f);
}

void fitStairStride(const StairFlight& flight, PlayerStride& stride, glm::vec3 velocity) {
    const float speed = std::abs(glm::dot(velocity, flight.uphill));
    if (speed < .2f) return;
    // One tread per walking step. Take several at a run, shortening the
    // support phase so that the trailing leg stays within reach.
    const float count = std::clamp(std::round(speed * .19f / flight.depth), 1.f, 3.f);
    const float interval = std::min(stride.interval, std::max(.15f, count * flight.depth / speed));
    stride.contact = std::min({stride.contact, 1.08f * interval, .46f / speed});
    stride.interval = interval;
}

glm::vec3 stairTarget(const StairFlight& flight, glm::vec3 predicted, const PlayerFootPose* walkingSupport) {
    // The rounded controller rides above the plane. Favour the higher of
    // two close treads to limit the required hip drop.
    const float distance = flight.along(predicted);
    float target = distance;
    if (distance > -.15f && distance < flight.run + .15f) target += .3f * flight.depth;
    if (walkingSupport) {
        // A restart midway up a flight should still use the next tread,
        // even if the body is near its leading edge.
        const float d = flight.along(walkingSupport->sole);
        const float index = std::clamp(std::floor(d / flight.depth), -1.f, float(flight.treads));
        target = std::clamp(target, (index - .5f) * flight.depth, (index + 1.5f) * flight.depth);
    }
    return predicted + (target - distance) * flight.uphill;
}

void stairSwing(const StairFlight& flight, PlayerFootPose& foot, const PlayerFootPose& from,
                const PlayerFootPose& goal, float progress) {
    if (std::abs(glm::dot(foot.sole - flight.bottom, flight.right)) > flight.halfWidth) return;
    // Interpolate the uphill edge of the shoe. A toe can otherwise sweep
    // through the next riser in the middle of a turn on a single tread.
    const auto edge = [&](const PlayerFootPose& pose) {
        const float angle = glm::radians(pose.yawDegrees);
        const glm::vec3 facing(std::cos(angle), 0, std::sin(angle));
        return flight.along(pose.sole) + uphillExtent(flight, facing);
    };
    const float rise = goal.sole.y - from.sole.y;
    const bool upStep = rise > .05f, downStep = rise < -.05f;
    // Lift vertically before moving forward. On descent, reach the
    // destination horizontally before lowering the heel past the lip.
    const float steps = std::max(1.f, std::abs(rise) / flight.rise);
    const float span = std::abs(edge(goal) - edge(from)) / flight.depth;
    const float pause = .48f / std::max({2.f, steps, span});
    const float t = glm::smoothstep(upStep ? pause : 0.f, downStep ? 1.f - pause : 1.f, progress);
    const float target = glm::mix(edge(from), edge(goal), t);
    foot.sole += (target - edge(foot)) * flight.uphill;
    foot.normal = up;
    if (upStep || downStep) {
        const float lift = glm::smoothstep(0.f, pause, upStep ? progress : 1.f - progress);
        const float minimum = std::min(from.sole.y, goal.sole.y) + lift * std::min(flight.rise, std::abs(rise));
        foot.sole.y = std::max(foot.sole.y, minimum);
    }
    foot.sole.y = std::max(foot.sole.y, flight.treadHeight(target));
}
} // namespace viewer
