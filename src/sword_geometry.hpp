#pragma once
#include "model.hpp"
namespace viewer {
// Metres. The two hexagonal prisms meet at the origin, blade along +Y.
inline constexpr float laserBladeRadius = .016f;
Model makeSwordModel();
}
