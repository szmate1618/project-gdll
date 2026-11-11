#pragma once

#include "item_model.hpp"

namespace viewer {
// Kilograms per primitive, in model.parts order. Explicit masses must cover
// every part and sum to model.massKg. Legacy models distribute their recorded
// total by solid volume and approximate material density.
std::vector<float> itemPartMasses(const ItemModelConfig& model);
} // namespace viewer
