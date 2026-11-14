#pragma once

#include "animated_model.hpp"

namespace viewer {

constexpr float zombieAnimationBlendSeconds = .18f;

// Source and destination are model-space bone poses. Blend local rotations
// along the shortest arc, retaining the hierarchy and affine scale/shear.
std::vector<glm::mat4> blendZombiePose(const AnimatedModel& asset,
    const std::vector<glm::mat4>& from, const std::vector<glm::mat4>& to, float weight);
float zombieAnimationBlendWeight(float elapsed);

// Published only during a nearby camera transition. The destination frame is
// published separately, so hit queries and death velocity samples can reproduce
// both the current blend and an earlier point on the same transition.
struct ZombieAnimationBlend {
    std::vector<glm::mat4> fromPose, pose;
    float elapsed = 0;
};
} // namespace viewer
