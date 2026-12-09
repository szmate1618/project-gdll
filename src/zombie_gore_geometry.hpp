#pragma once

#include "model.hpp"

namespace viewer {
// Render-only geometry. The cap projection preserves triangle and vertex IDs.
Model shadedZombieCut(const Model& prepared);
Model zombieCavityContents();
} // namespace viewer
