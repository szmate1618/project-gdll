#pragma once

#include "model.hpp"

namespace locomotion {
constexpr float vaultLane = 12.f; // X centre, beyond the flat running lane.
// The renderer and the controller use the same metre-scale geometry.
viewer::Model course();
}
