#pragma once
#include "model.hpp"
#include "inventory/chop_geometry.hpp"

namespace viewer {
class Item;
// Callers without a weapon instance use the installed catalog definition.
const Item& defaultAxe();
const ChopGeometry& chopGeometry(const Item& item);
Model makeAxeModel(const ChopGeometry& geometry);
inline Model makeAxeModel() { return makeAxeModel(chopGeometry(defaultAxe())); }
}
