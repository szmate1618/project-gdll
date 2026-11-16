#pragma once

#include "inventory/item.hpp"

namespace viewer::household_furniture {
// Native domestic props, authored as exact physical boxes in Y-up metres.
// The floor is Y=0 and the front is +Z. Doors belong to each rigid compound.
Item makeWardrobe();
Item makeRefrigerator();
Item makeCooker();
Item makeWashingMachine();
Item makeToilet();
// Freestanding posts and boards; the four horizontal support boards are named
// shelf_lower, shelf_middle, shelf_upper and shelf_top.
Item makeShelvingUnit();
}
