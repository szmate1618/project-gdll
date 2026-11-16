#pragma once

#include "inventory/item.hpp"
#include <cstdint>

namespace viewer {
enum class FurnitureKind { Sofa, DiningTable, Chair, Bed, KitchenCupboard, Pillow };
// Native prototypes travel by ID. Increment when their geometry/physics change
// so clients with different compiled definitions fail the content handshake.
inline constexpr std::uint32_t furnitureCatalogVersion = 1;

// Immutable, complete item definitions. Models use Y-up metres, rest on Y=0,
// and face +Z. Cushions belong to their furniture's rigid compound; the pillow
// is a separate item so it can be placed and moved independently.
const Item& furnitureItem(FurnitureKind kind);
} // namespace viewer
