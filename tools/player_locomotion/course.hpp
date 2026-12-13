#pragma once

#include "fps_controller.hpp"
#include "model.hpp"

namespace locomotion {
constexpr float vaultLane = 12.f; // X centre, beyond the flat running lane.
constexpr float climbLane = -12.f;
viewer::FPSInput traversalReplay(float seconds);
viewer::FPSInput directionReplay(float seconds);
// The renderer and the controller use the same metre-scale geometry.
viewer::Model course();
}
