#pragma once

#include "model.hpp"

namespace viewer {
// Render-only geometry. The cap projection preserves triangle and vertex IDs.
Model shadedZombieCut(const Model& prepared);
Model zombieCavityContents(bool brain = false);
Model zombieRopeSegment();
glm::mat4 zombieRopeTransform(glm::vec3 start, glm::vec3 end);
} // namespace viewer
