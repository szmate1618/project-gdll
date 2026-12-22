#include "player_locomotion.hpp"

#include "collision_world.hpp"
#include "fps_controller.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
using glm::vec3;
constexpr vec3 up{0, 1, 0};
constexpr float walkable = .7071f;

vec3 heading(float yaw) {
    const float a = glm::radians(yaw);
    return {std::cos(a), 0, std::sin(a)};
}

// Project the actual heel and toe corners with the same basis as the skin.
std::array<vec3, 4> footprint(vec3 point, vec3 normal, vec3 front) {
    const auto left = glm::normalize(glm::cross(normal, front));
    const auto along = glm::cross(left, normal);
    const auto toe = point + .20f * along;
    const auto heel = point - .07f * along;
    return {toe + .05f * left, toe - .05f * left, heel + .05f * left, heel - .05f * left};
}

float rise(vec3 normal, vec3 offset) {
    return -(normal.x * offset.x + normal.z * offset.z) / normal.y;
}

// Allow a grade change between neighbouring triangles, but never average
// the two sides of a vertical curb into a fictitious sloping support.
bool discontinuity(vec3 a, vec3 b, vec3 offset) {
    return offset.y > std::max(rise(a, offset), rise(b, offset)) + .035f;
}
} // namespace

std::optional<PlayerFootPose> PlayerGround::terrainLanding(vec3 point, float yaw) const {
    // Include the next high step so the swing foot can lift before the
    // controller clears the lip. The lower probe still rejects a deep drop.
    const float floor = point.y - .34f, ceiling = point.y + .46f;
    const auto front = heading(yaw);
    const auto left = glm::cross(up, front);
    WalkingGroundCache cache;
    for (int attempt = 0; attempt <= 6; ++attempt) {
        const auto center = world.walkingGroundAt(point.x, point.z, floor, ceiling, &cache);
        if (!center || center->normal.y < walkable) return {};
        point.y = center->height;
        auto normal = center->normal;
        auto corners = footprint(point, normal, front);
        unsigned blocked = 0;
        bool fit = true;
        for (int i = 0; i < 4; ++i) {
            auto& p = corners[i];
            const auto hit = world.walkingGroundAt(p.x, p.z, p.y - .31f, p.y + .46f, &cache);
            if (!hit || hit->normal.y < walkable) {
                fit = false;
                continue;
            }
            p.y = hit->height;
            if (discontinuity(normal, hit->normal, p - point)) blocked |= 1u << i;
            if (discontinuity(hit->normal, normal, point - p)) fit = false;
        }
        if (blocked) {
            // Keep the ankle on its original level. Back away from a
            // blocked toe, heel or long edge, including in reverse travel.
            const auto away = (blocked & 5) == 5 ? -left : (blocked & 10) == 10 ? left :
                              (blocked & 3) ? -front : front;
            point += .04f * away;
            const auto support = world.walkingGroundAt(point.x, point.z, floor, ceiling, &cache);
            if (!support || std::abs(support->height - center->height) > .045f) return {};
            continue;
        }
        if (fit) {
            const auto toe = corners[0] + corners[1] - corners[2] - corners[3];
            const auto across = corners[1] + corners[3] - corners[0] - corners[2];
            const auto plane = glm::normalize(glm::cross(across, toe));
            if (plane.y >= walkable && glm::dot(normal, plane) < .999999f) {
                normal = plane;
                // The rigid sole must rest on the highest point of a
                // convex seam, even when the ankle is over a lower face.
                float lift = 0;
                for (auto p : footprint(point, normal, front)) {
                    const auto h = world.walkingGroundAt(p.x, p.z, p.y - .08f, p.y + .08f, &cache);
                    if (h) lift = std::max(lift, h->height - p.y);
                }
                point.y += lift;
            }
        }
        return PlayerFootPose{point, normal, yaw};
    }
    return {};
}

void PlayerGround::clearTerrain(PlayerFootPose& foot, const PlayerFootPose& from,
                                const PlayerFootPose& goal) const {
    const float top = std::max(from.sole.y, goal.sole.y) + .05f;
    WalkingGroundCache cache;
    float lift = 0;
    for (auto p : footprint(foot.sole, foot.normal, heading(foot.yawDegrees))) {
        const auto h = world.walkingGroundAt(p.x, p.z, p.y - .01f, std::max(top, p.y + .07f), &cache);
        if (h && h->normal.y >= walkable) lift = std::max(lift, h->height - p.y);
    }
    foot.sole.y += lift;
}

void PlayerLocomotion::balance(float dt, const FPSState& player, bool stairs) {
    if (pose_.airborne || player.vault || pose_.posture > 1 || stairs) {
        grade_ = {};
        return;
    }
    const auto front = heading(pose_.pelvisYaw);
    const auto left = glm::cross(up, front);
    const auto& a = pose_.legs[0];
    const auto& b = pose_.legs[1];
    // Support normals follow the slope during single support. With both
    // feet down, differences in contact height also reveal a split stance.
    vec3 n = player.groundNormal;
    if (a.planted) n += a.foot.normal;
    if (b.planted) n += b.foot.normal;
    glm::vec2 grade = n.y > .7f ? glm::vec2(rise(n, front), rise(n, left)) : glm::vec2{};
    if (a.planted && b.planted) {
        const auto span = a.foot.sole - b.foot.sole;
        const glm::vec2 d(glm::dot(span, front), glm::dot(span, left));
        grade += d * ((span.y - glm::dot(grade, d)) / std::max(.06f, glm::dot(d, d)));
    }
    grade_ = glm::mix(grade_, glm::clamp(grade, -1.f, 1.f), dt > 0 ? 1 - std::exp(-13.f * dt) : 1.f);
    if (glm::dot(grade_, grade_) < .00001f) return;
    const auto g = grade_ * (1 - .5f * pose_.posture);
    pose_.pelvis += .05f * (g.x * front + g.y * left);
    // Raise the uphill hip and incline the chest uphill, keeping the
    // head's absolute orientation available for the look and lean layers.
    auto& gait = pose_.gait;
    const auto torso = gait.hips * gait.chest;
    const auto lean = glm::angleAxis(.24f * g.x, vec3(1,0,0)) * glm::angleAxis(-.12f * g.y, vec3(0,0,1));
    gait.hips = glm::angleAxis(.28f * g.y, vec3(0,0,1)) * gait.hips;
    gait.chest = glm::inverse(gait.hips) * lean * torso;
    gait.head = glm::inverse(lean * torso) * torso * gait.head;
}
} // namespace viewer
