#pragma once

#include "inventory/item.hpp"

namespace viewer::shop_furniture {
// Native colored box compounds in local Y-up metres, resting on Y=0.
// Shelves/counters face customers along +Z. Register +Z is its operator face.
// Products and cartons remain independent items, never baked shelf contents.
Item shelf();
Item gondola();
Item checkoutCounter();
Item cashRegister();
Item refrigerator();
Item stockCarton();
Item productPacket();

// Shelf supports: shelf_lower/middle/upper/top, top Y=.18/.65/1.12/1.59.
// Gondola supports: front_shelf_* at Z=.205 and back_shelf_* at Z=-.205,
// top Y=.16/.56/.96/1.36. Both sides have usable .37 m deep boards.
// Checkout: countertop Y=.95, conveyor Y=.962, register_top Y=.975.
// The .40 x .68 m register_top is centred at local X=.525, Z=0.
// Refrigerator: shelf_lower/middle/upper/top, top Y=.32/.73/1.14/1.55.
}
