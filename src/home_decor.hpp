#pragma once

#include "inventory/item.hpp"

namespace viewer::home_decor {
// Native household decorations, built from colored physical boxes in local
// Y-up metres. Each rests at Y=0 and faces +Z. Lamps and televisions are visual
// props; they do not add an electrical or lighting simulation.
Item tableLamp();
Item television();
Item rug();
Item laundryBasket();
Item teddyBear();
}
