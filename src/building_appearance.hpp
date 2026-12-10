#pragma once

#include "model.hpp"

namespace viewer {

// Prepare the generated town's render attributes before GPU upload. Positions,
// indices, draw order, bounds, and door and window openings stay unchanged.
void prepareBuildingAppearance(Model& model);

} // namespace viewer
