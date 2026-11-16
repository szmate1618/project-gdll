#pragma once

#include "inventory/item.hpp"

namespace viewer::industrial_furniture {
// Native colored box compounds in local Y-up metres, resting on Y=0 and
// facing +Z. Tools, stock and pallets remain independent physical items.
Item workbench();
Item toolCabinet();
Item toolbox();
Item palletRack();
Item woodenPallet();
Item partsBin();
Item shippingCrate();
Item handTruck();

// Real horizontal support boxes, named for placement:
// worktop: 1.80 x .70 m, top Y=.90.
// cabinet_top: .80 x .50 m, top Y=1.00.
// shelf_lower/middle/upper: 2.04 x .96 m, top Y=.23/1.01/1.79.
// pallet_deck: 1.20 x .40 m at Z=0, top Y=.144. Two further deck
// boards at Z=+/-.32 span the full .80 m pallet depth with .04 m gaps.
}
