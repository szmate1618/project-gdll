#pragma once

#include <glm/vec3.hpp>

namespace viewer {
// World-space impulse in N*s at default strength, for a normalized aim
// direction, object mass in kg and charge [0, 1]. PlayerInteraction scales
// the impulse by the arm speed multiplier captured when charging began.
// Project approximation and research background: ATTRIBUTION.md,
// "Gameplay research references". Parameters are game tuning, not study fits.
glm::vec3 objectThrowImpulse(glm::vec3 direction, float massKg, float charge);
} // namespace viewer
