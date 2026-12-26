#pragma once

#include "animated_model.hpp"

namespace viewer {

// One world-space pose and one output matrix per skeleton node. A pose may
// be a frame within a baked clip. Exact in-place conversion is supported.
void applyInverseBinds(const AnimatedModel& model, const glm::mat4* pose, glm::mat4* output);

// For queries that also need to retain the original unskinned pose.
struct SkinningPalette {
    SkinningPalette(const AnimatedModel& model, const std::vector<glm::mat4>& pose);
    std::vector<glm::mat4> bones;
};

} // namespace viewer
