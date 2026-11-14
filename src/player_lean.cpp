#include "player_lean.hpp"
#include "collision_world.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
float scale(float eyeHeight) { return std::clamp(eyeHeight / 1.7f, .45f, 1.f); }
glm::vec3 forward(float yaw) {
    const float a = glm::radians(yaw);
    return {std::cos(a), 0, std::sin(a)};
}
}
glm::mat4 playerLeanTransform(glm::vec3 eye, float eyeHeight, float yaw, float lean) {
    const auto pivot = eye - glm::vec3(0, .70f * scale(eyeHeight), 0);
    return glm::translate(glm::mat4(1), pivot) *
        glm::rotate(glm::mat4(1), glm::radians(30.f * lean), forward(yaw)) *
        glm::translate(glm::mat4(1), -pivot);
}
glm::vec3 playerLeanEyeOffset(float eyeHeight, float yaw, float lean) {
    if (lean == 0) return glm::vec3(0);
    return glm::vec3(playerLeanTransform({}, eyeHeight, yaw, lean) * glm::vec4(0,0,0,1));
}
float updatePlayerLean(float current, float requested, float dt, glm::vec3 eye,
                       float eyeHeight, float yaw, const CollisionWorld& world, bool seated) {
    if (!std::isfinite(requested) || !std::isfinite(dt) || dt <= 0) return current;
    const float target = std::clamp(requested, -1.f, 1.f);
    const float desired = current + std::clamp(target - current, -5.f * dt, 5.f * dt);
    if (desired == 0) return 0;
    const auto right = glm::cross(forward(yaw), glm::vec3(0,1,0));
    const float s = scale(eyeHeight);
    const glm::vec3 samples[] = {eye, eye + right * (.18f*s) - glm::vec3(0,.23f*s,0),
        eye - right * (.18f*s) - glm::vec3(0,.23f*s,0)};
    const auto clear = [&](float amount) {
        const auto transform = playerLeanTransform(eye, eyeHeight, yaw, amount);
        for (const auto point : samples) {
            const auto moved = glm::vec3(transform * glm::vec4(point, 1));
            // The ray prevents crossing thin faces, the sphere reserves room
            // for the head/shoulder and the camera's near plane.
            if (!world.lineOfSight(point, moved)) return false;
            const float radius = .12f*s;
            for (const auto& contact : world.contacts(moved - glm::vec3(0,radius,0), radius, radius*2,
                    0, 0, seated ? ContactPolicy::seatedLean : ContactPolicy::complete))
                if (contact.depth > .001f) return false;
        }
        return true;
    };
    float allowed = 0;
    // At most 3.7 cm between samples. Check from neutral so movement, changes
    // of stance and turning cannot carry an already leaned head through cover.
    const int steps = static_cast<int>(std::ceil(std::abs(desired) * 10));
    for (int i = 1; i <= steps; ++i) {
        const float candidate = desired * float(i) / float(steps);
        if (!clear(candidate)) {
            float blocked = candidate;
            for (int j = 0; j < 7; ++j) {
                const float middle = (allowed + blocked) * .5f;
                if (clear(middle)) allowed = middle; else blocked = middle;
            }
            break;
        }
        allowed = candidate;
    }
    return allowed;
}
} // namespace viewer
