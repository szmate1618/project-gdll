#pragma once

#include "fps_controller.hpp"
#include "model.hpp"

namespace locomotion {
constexpr float vaultLane = 12.f; // X centre, beyond the flat running lane.
constexpr float climbLane = -12.f;
viewer::FPSInput traversalReplay(float seconds);
viewer::FPSInput directionReplay(float seconds);
constexpr glm::vec3 curveSpawn{0, 1.7f, 20.f};
viewer::FPSInput curveReplay(float seconds);
constexpr glm::vec3 transitionSpawn{0, 1.7f, 23.f};
viewer::FPSInput transitionReplay(float seconds);
constexpr glm::vec3 interruptionSpawn{0, 1.7f, 30.f};
viewer::FPSInput interruptionReplay(float seconds);
// Start in the flat lane leading to the wall.
constexpr glm::vec3 stopSpawn{4, 1.7f, 16.5f};
viewer::FPSInput stopReplay(float seconds);
// The renderer and the controller use the same metre-scale geometry.
viewer::Model course();
}
