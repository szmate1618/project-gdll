#include "weapon_aim.hpp"
#include "weapon_accuracy.hpp"
#include "camera.hpp"
#include "fps_controller.hpp"
#include "player_injury_arms.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
float gripPenalty(const PlayerHealth* health) {
    if (!health) return 0;
    const auto arms = playerInjuryArms(*health);
    return std::max({arms.left.hand, arms.left.forearm, arms.left.upperArm,
                     arms.right.hand, arms.right.forearm, arms.right.upperArm});
}

float byPosture(float posture, float crouch, float prone) {
    return posture < 1 ? glm::mix(1.f, crouch, posture) : glm::mix(crouch, prone, posture - 1);
}
} // namespace

void WeaponAim::update(float dt, std::size_t slot, bool aiming, bool reloading, float speed) {
    if (slot != slot_) lift_ = 0;
    slot_ = slot;
    if (!std::isfinite(dt) || dt <= 0) return;
    seconds_ += dt;
    // Recent sprint effort persists briefly after braking, even with full stamina.
    const float effort = glm::smoothstep(3.f, 5.5f, speed);
    breath_ = glm::mix(effort, breath_, std::exp(-dt / (effort > breath_ ? .35f : 1.65f)));
    if (slot >= 3) return;
    const float target = reloading ? -1.f : aiming ? 1.f : -effort;
    constexpr float raiseSeconds[] = {.25f, .32f, .38f};
    const float step = dt / (target > 0 ? raiseSeconds[slot] : .20f);
    lift_ += std::clamp(target - lift_, -step, step);
}

FirearmSight WeaponAim::sight(const WeaponConfig& weapon, float speed, float posture, const FPSConfig& movement,
                             const PlayerExertion& exertion, const PlayerHealth* health, bool scoped) const {
    FirearmSight sight;
    sight.spread = hipFireInaccuracy(weapon, speed, posture, movement, scoped);
    if (scoped || slot_ >= 3 || weapon.aimedInaccuracyDegrees <= 0) return sight;
    auto& pose = sight.pose;
    pose.raise = lift_ * std::abs(lift_) * (3 - 2 * std::abs(lift_));
    if (pose.raise <= 0) return sight;

    posture = std::clamp(posture, 0.f, 2.f);
    const float travel = movement.walkSpeed > 0 ? std::clamp(speed / movement.walkSpeed, 0.f, 2.f) : 0;
    const float fatigue = exertion.exhaustion();
    const float injury = gripPenalty(health);
    const float load = std::max(2.4f * breath_, 4.8f * fatigue);
    const float baseline = weapon.aimedInaccuracyDegrees;
    // Breathing has unit long-term RMS per axis. Reserve part of the
    // configured resting variance for this visible, correctable movement.
    const float visible = .78f * byPosture(posture, .86f, .42f);
    const float total = baseline * byPosture(posture, .7f, .4f);
    const float residual = total * std::sqrt(1 - visible * visible);
    const float sigma = residual + baseline * (.9f * travel + .25f * fatigue + .20f * injury);
    sight.spread = glm::mix(sight.spread, sigma, pose.raise);
    const double t = seconds_;
    const glm::vec2 breathing{1.35 * std::sin(1.71*t) + .42 * std::sin(3.13*t),
                              1.35 * std::sin(2.34*t) + .42 * std::sin(3.71*t)};
    const glm::vec2 tremor{std::sin(18*t) + .52 * std::sin(31*t),
                            std::sin(23*t) + .61 * std::sin(39*t)};
    const auto degrees = total * pose.raise *
        (visible * (1 + load + travel) * breathing + 1.9f * injury * tremor);
    // Keep even custom weapon settings inside the replicated sight range.
    pose.slope = glm::tan(glm::radians(glm::clamp(degrees, -4.f, 4.f)));
    return sight;
}

glm::vec2 FirearmSight::shotOffset(const Camera& camera, glm::vec2 randomDegrees) const {
    if (pose.slope == glm::vec2(0)) return randomDegrees;
    const auto forward = camera.direction();
    const auto aim = glm::normalize(glm::transpose(glm::mat3(camera.view())) * glm::vec3(pose.slope, -1));
    // Invert the same yaw then pitch basis used by inaccurateShotDirection.
    // This also handles camera roll when leaning and near-vertical views.
    const auto up = std::abs(forward.y) > .99f ? glm::vec3(0,0,1) : glm::vec3(0,1,0);
    const auto right = glm::normalize(glm::cross(forward, up));
    const float yaw = std::atan2(glm::dot(aim, right), glm::dot(aim, forward));
    const float pitch = std::asin(glm::dot(aim, glm::cross(right, forward)));
    return randomDegrees + glm::degrees(glm::vec2(yaw,pitch));
}
} // namespace viewer
