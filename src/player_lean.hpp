#pragma once
#include <glm/glm.hpp>

namespace viewer {
class CollisionWorld;
// Signed pose: -1 left, +1 right. Feet/hips stay planted. World Y is up.
glm::mat4 playerLeanTransform(glm::vec3 neutralEye, float eyeHeight, float yawDegrees, float lean);
glm::vec3 playerLeanEyeOffset(float eyeHeight, float yawDegrees, float lean);
// Recheck the entire arc from neutral, including after moving/turning next to a wall.
// Seated clearance ignores vehicle hulls, which surround the neutral seat already.
float updatePlayerLean(float current, float requested, float dt, glm::vec3 neutralEye,
                       float eyeHeight, float yawDegrees, const CollisionWorld& world, bool seated = false);
} // namespace viewer
