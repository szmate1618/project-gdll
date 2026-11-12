#pragma once

#include "item_model.hpp"

namespace viewer {
class Item;
// Total kilograms for the current quantity. Count stacks use individual items;
// metre stacks use integer millimetres. Nonstackable items ignore quantity.
float itemMassKg(const Item& item, int quantity);
// Preserve geometry while scaling total and component masses to the quantity.
ItemModelConfig itemStackModel(const Item& item, int quantity);
// Kilograms per primitive, in model.parts order. Explicit masses must cover
// every part and sum to model.massKg. Legacy models distribute their recorded
// total by solid volume and approximate material density.
std::vector<float> itemPartMasses(const ItemModelConfig& model);
} // namespace viewer
