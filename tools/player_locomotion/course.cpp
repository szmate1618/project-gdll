#include "course.hpp"

#include <algorithm>
#include <cmath>

namespace locomotion {
namespace {
using glm::vec3;
void quad(viewer::Primitive& mesh, vec3 a, vec3 b, vec3 c, vec3 d, vec3 color) {
    const auto normal = glm::normalize(glm::cross(b - a, c - a));
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    for (const auto& p : {a, b, c, d})
        mesh.vertices.push_back({p, normal, {}, glm::vec4(color, 1)});
    for (const auto i : {0, 1, 2, 0, 2, 3}) mesh.indices.push_back(first + i);
}

void block(viewer::Primitive& mesh, float x0, float x1, float z0, float z1,
           float back, float front, vec3 top, float opening = 0.f) {
    const vec3 a{x0, back, z0}, b{x0, front, z1}, c{x1, front, z1}, d{x1, back, z0};
    const vec3 e{x0, -.05f, z0}, f{x0, -.05f, z1}, g{x1, -.05f, z1}, h{x1, -.05f, z0};
    quad(mesh, a, b, c, d, top);
    const vec3 fascia{.37f, .46f, .52f};
    const vec3 cut(0, opening, 0);
    quad(mesh, f, g, c - cut, b - cut, fascia);
    quad(mesh, h, e, a, d, fascia);
    quad(mesh, e, f, b, a, fascia);
    quad(mesh, g, h, d, c, fascia);
}

void terrainLane(viewer::Primitive& mesh) {
    // Metres along the lane and independent left/right heights. The bank
    // returns to level before a 35-degree ascent and descent.
    struct Section { float along, left, right; };
    constexpr Section profile[] = {
        {0,.17f,.17f}, {.8f,.17f,.17f}, {1.8f,.69f,.09f}, {2.8f,.69f,.09f},
        {3.8f,.41f,.41f}, {5.4f,1.53f,1.53f}, {6,1.53f,1.53f},
        {7.6f,.41f,.41f}, {8.15f,.23f,.31f}, {8.6f,.17f,.17f}, {9.25f,.17f,.17f}
    };
    static constexpr float x = terrainSpawn.x, width = 1.04f;
    const auto left = [](Section s) { return vec3{x - width, s.left, -s.along}; };
    const auto right = [](Section s) { return vec3{x + width, s.right, -s.along}; };
    const auto base = [](vec3 p) { return vec3(p.x, -.04f, p.z); };
    const vec3 side{.29f, .43f, .49f}, curb{1, .61f, .19f};
    auto a = left(profile[0]), b = right(profile[0]);
    quad(mesh, base(a), base(b), b, a, curb);
    for (std::size_t i = 1; i < std::size(profile); ++i) {
        const auto c = left(profile[i]), d = right(profile[i]);
        quad(mesh, c, a, b, d, i % 2 ? vec3{.49f,.73f,.70f} : vec3{.57f,.77f,.76f});
        quad(mesh, base(c), base(a), a, c, side);
        quad(mesh, base(b), base(d), d, b, side);
        a = c;
        b = d;
    }
    quad(mesh, base(b), base(a), a, b, curb);
}
} // namespace

const std::vector<viewer::StairFlight>& stairs() {
    static const std::vector<viewer::StairFlight> flights{{{stairSpawn.x, 0, 0}, {stairSpawn.x, 2.34f, -3.6f}, 2.4f}};
    return flights;
}

viewer::Model course(bool drawSteps) {
    viewer::Model model;
    model.primitives.resize(2);
    model.draws.push_back({0, glm::mat4(1), "terrain"});
    model.draws.push_back({1, glm::mat4(1), "course"});
    constexpr float extent = 40;
    quad(model.primitives[0], {-extent, 0, -extent}, {-extent, 0, extent},
         {extent, 0, extent}, {extent, 0, -extent}, {.74f, .79f, .82f});
    auto& obstacles = model.primitives[1];
    const vec3 surface{.63f, .72f, .76f};
    // Three 18 cm rises straight ahead, a parallel ramp to the left, a wall to the right.
    block(obstacles, -1.25f, 1.25f, -.55f, 0, .18f, .18f, surface);
    block(obstacles, -1.25f, 1.25f, -1.1f, -.55f, .36f, .36f, surface);
    block(obstacles, -5.25f, 1.25f, -4.f, -1.1f, .54f, .54f, surface);
    block(obstacles, -5.25f, -2.75f, -1.1f, 1.6f, .54f, 0, surface);
    block(obstacles, -5.25f, 1.25f, -6.7f, -4.f, 0, .54f, surface);
    block(obstacles, 2.75f, 5.25f, -.45f, 0, 1.3f, 1.3f, surface);
    // Narrow barriers in the outer lane, clear of the stair and wall replays.
    const vec3 lip{1.f, .62f, .18f};
    block(obstacles, vaultLane - 1.25f, vaultLane + 1.25f, -.36f, 0, .76f, .76f, lip);
    block(obstacles, vaultLane - 1.25f, vaultLane + 1.25f, -4.48f, -4, .90f, .90f, lip);
    terrainLane(obstacles);
    for (float x : {carrySpawn.x, carrySpawn.x + 3.4f})
        block(obstacles, x - .55f, x + .55f, 2.03f, 2.58f, .68f, .68f, {.38f,.58f,.64f});
    const float x = ledgeSpawn.x;
    block(obstacles, x - 1.25f, x + 1.25f, -.36f, 0, .48f, .48f, lip);
    block(obstacles, x - 1.25f, x + 1.25f, -4.36f, -4, .66f, .66f, lip);
    block(obstacles, x - 1.4f, x + 1.4f, -14, -8, 2.10f, 2.10f, {.28f, .77f, .72f});
    block(obstacles, climbLane - 1.4f, climbLane + 1.4f, -.4f, 0, .86f, .86f, lip);
    block(obstacles, climbLane - 1.4f, climbLane + 1.4f, -10.6f, -5.5f, 1.45f, 1.45f, {.28f, .77f, .72f});
    const auto& stair = stairs().front();
    const auto left = stair.bottom - stair.halfWidth * stair.right;
    const auto right = stair.bottom + stair.halfWidth * stair.right;
    const float top = stair.rampHeight(stair.run);
    block(obstacles, left.x, right.x, -7.f, -stair.run, top, top, surface, drawSteps ? 2 * stair.rise : 0);
    if (drawSteps) {
        const auto first = obstacles.vertices.size();
        stair.appendSteps(obstacles);
        for (auto i = first; i < obstacles.vertices.size(); ++i)
            obstacles.vertices[i].color *= glm::vec4(surface, 1);
    } else {
        const auto slope = glm::vec3(0, top, -stair.run);
        quad(obstacles, left, right, right + slope, left + slope, surface);
    }
    model.boundsMin = {-extent, -.05f, -extent};
    model.boundsMax = {extent, top, extent};
    return model;
}

viewer::FPSInput carryReplay(float t) {
    viewer::FPSInput input;
    if (t >= 3.25f && t < 6.50f) input.right = .35f;
    return input;
}

Parcel carryTargets(float t, vec3 root, viewer::PlayerUpperBody& body) {
    // Animate the load independently of the skeleton. Each palm tracks
    // the same local grip throughout the lift, sideways carry and set-down.
    const float lift = glm::smoothstep(1.75f, 3.f, t) - glm::smoothstep(7.7f, 9.2f, t);
    const float turn = glm::smoothstep(3.f, 4.7f, t) - glm::smoothstep(6.6f, 7.7f, t);
    Parcel box;
    box.center = {root.x, .68f + Parcel::extent.y + .40f * lift, root.z - .68f + .18f * lift};
    box.rotation = glm::angleAxis(.38f * turn, vec3{0,1,0});
    body.pitch = -24 * (glm::smoothstep(.2f, .9f, t) - glm::smoothstep(9.7f, 10.6f, t)) + 15 * lift;
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.f : 1.f;
        auto& target = body.targets[i];
        target.weight = glm::smoothstep(.4f + .55f * i, 1.1f + .55f * i, t) -
                        glm::smoothstep(9.3f + .4f * i, 10.f + .4f * i, t);
        target.palm = box.center + box.rotation * vec3{side * (Parcel::extent.x + .017f), 0, 0};
        target.elbow = root + vec3{.35f * side, .86f + .22f * lift, -.16f};
        const vec3 fingers{0,0,-1}, inward{-side,0,0};
        target.orientation = box.rotation * glm::quat_cast(glm::mat3(glm::cross(fingers, inward), fingers, inward));
    }
    return box;
}

viewer::FPSInput terrainReplay(float t) {
    viewer::FPSInput input;
    if ((t >= .30f && t < 3.55f) || (t >= 4.35f && t < 11.25f)) input.forward = .4f;
    return input;
}

viewer::FPSInput ledgeReplay(float t) {
    // Two automatic crossings, catch and drop, then catch and pull up.
    viewer::FPSInput input;
    input.run = (t >= .2f && t < 4.3f) || (t >= 6.7f && t < 7.35f);
    if (input.run || (t >= 10.7f && t < 11.6f)) input.forward = 1;
    if (t >= 5.7f && t < 5.84f) input.forward = -1;
    input.jump = (t >= 4.1f && t < 4.22f) || (t >= 7.2f && t < 7.32f) || (t >= 9.f && t < 9.12f);
    return input;
}

viewer::FPSInput traversalReplay(float seconds) {
    // Run over the first barrier without jumping, then walk to the platform
    // and use the same forward jump as an interactive climb.
    viewer::FPSInput input;
    if (seconds >= .3f && seconds < 5.38f) input.forward = 1;
    input.run = input.forward > 0 && seconds < 2.42f;
    input.jump = seconds >= 3.15f && seconds < 3.25f;
    return input;
}

viewer::FPSInput directionReplay(float time) {
    // Keep the chest facing the camera through a slow shuffle, a fast
    // lateral reversal and a backpedal. Finish with a running cut and stop.
    viewer::FPSInput input;
    if (time < .3f) return input;
    if (time < 1.65f) input.right = -.36f;
    else if (time < 3.1f) input.right = 1.f;
    else if (time < 4.4f) {
        input.right = -1.f;
        input.run = true;
    } else if (time < 5.45f) input.forward = input.right = -.55f;
    else if (time < 6.9f) input.forward = -.93f;
    else if (time < 9.85f) {
        input.forward = 1.f;
        input.run = time > 7.65f;
    }
    if (time < 10.5f) input.yawDegrees += 155.f * glm::smoothstep(8.42f, 8.68f, time);
    return input;
}

viewer::FPSInput curveReplay(float time) {
    // Two loops in opposite directions, then move across the view and back.
    viewer::FPSInput input;
    if (time < .3f) return input;
    input.yawDegrees += 120.f * (std::clamp(time - 1.25f, 0.f, 3.f) - std::clamp(time - 4.55f, 0.f, 3.f));
    if (time < 7.9f) {
        input.forward = 1;
        input.run = time >= 4.25f;
    } else if (time < 9.1f) input.forward = input.right = .65f;
    else if (time < 10.1f) input.right = -1;
    else if (time < 11.35f) input.forward = -.8f;
    return input;
}

viewer::FPSInput transitionReplay(float time) {
    // Keep the view steady through a walk, a sidestep, a sprint and two
    // right-angle changes of travel at different speeds.
    viewer::FPSInput input;
    if (time >= .3f && time < 1.42f) input.forward = 1;
    if (time >= 2.15f && time < 3.1f) input.right = 1;
    if (time >= 3.8f && time < 4.9f) {
        input.forward = 1;
        input.run = true;
    }
    if (time >= 5.9f && time < 6.75f) input.forward = 1;
    if (time >= 6.75f && time < 7.5f) input.right = 1;
    if (time >= 8.3f && time < 10.4f) {
        input.run = true;
        if (time < 9.4f) input.forward = 1;
        else input.right = -1;
    }
    return input;
}

viewer::FPSInput diagonalReplay(float t) {
    viewer::FPSInput input;
    if (t >= .25f && t < 1.45f) input.forward = input.right = 1;
    if (t >= 2.1f && t < 3.3f) input.forward = input.right = -1;
    if (t >= 4.f && t < 6.85f) {
        input.forward = 1;
        if (t >= 4.9f) input.right = t < 5.85f ? 1 : -1;
    }
    if (t >= 7.6f && t < 11.15f) {
        input.forward = 1;
        input.run = true;
        if (t >= 8.7f) input.right = t < 9.9f ? -1 : 1;
    }
    return input;
}

viewer::FPSInput interruptionReplay(float time) {
    // Resume before the stop finishes, cancel a cut, then reverse both
    // longitudinally and laterally without turning the camera.
    viewer::FPSInput input;
    if ((time >= .3f && time < 1.6f) || (time >= 1.75f && time < 2.45f))
        input.forward = 1;
    if (time >= 3.2f && time < 5.2f) {
        if (time >= 4.35f && time < 4.6f) input.right = 1;
        else input.forward = 1;
    }
    if (time >= 6.f && time < 8.4f)
        input.forward = time >= 7.f && time < 7.7f ? -1.f : 1.f;
    if (time >= 9.f && time < 11.25f)
        input.right = time < 9.7f || (time >= 10.35f && time < 10.65f) ? 1.f : -1.f;
    input.run = input.forward != 0 || input.right != 0;
    return input;
}

viewer::FPSInput stairReplay(float time) {
    viewer::FPSInput input;
    if ((time >= .25f && time < 2.75f) || (time >= 3.35f && time < 5.85f) ||
        (time >= 6.95f && time < 11.8f)) input.forward = .36f;
    if (time >= 6.f) input.yawDegrees = 90;
    return input;
}

viewer::FPSInput turnReplay(float time) {
    viewer::FPSInput input;
    // Alternate measured turns with a full continuous spin. Leave the last
    // two turns before the trailing foot plants, at a walk then at a run.
    float yaw = -90.f;
    if (time >= .4f) yaw += 45.f;
    if (time >= 1.65f) yaw -= 90.f;
    if (time >= 3.15f) yaw += 180.f;
    yaw -= std::clamp(time - 4.9f, 0.f, 3.f) * 120.f;
    if (time >= 8.55f) yaw -= 135.f;
    if (time >= 10.1f) yaw += 135.f;
    input.yawDegrees = std::remainder(yaw, 360.f);
    if ((time >= 8.76f && time < 9.55f) || (time >= 10.29f && time < 11.4f)) input.forward = 1;
    input.run = time >= 10.29f;
    return input;
}

viewer::FPSInput stopReplay(float time) {
    // A tap, a slow step, walking and running stops, a reversal, then
    // hold forward against the wall. Only ordinary controller inputs.
    viewer::FPSInput input;
    if (time >= .3f && time < .4f) input.forward = 1;
    if (time >= 1.15f && time < 2.f) input.forward = .36f;
    if (time >= 2.85f && time < 4.f) input.forward = 1;
    if (time >= 4.95f && time < 6.3f) {
        input.forward = 1;
        input.run = true;
    }
    if (time >= 7.35f && time < 8.25f) input.forward = 1;
    if (time >= 8.25f && time < 8.95f) input.forward = -1;
    if (time >= 9.55f) input.forward = 1;
    return input;
}
} // namespace locomotion
