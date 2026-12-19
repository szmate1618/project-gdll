#pragma once

#include "inventory/item.hpp"
#include <array>
#include <cstdint>

namespace viewer {
enum class FurnitureKind {
    Sofa, DiningTable, Chair, Bed, KitchenCupboard, Pillow,
    Wardrobe, Refrigerator, Cooker, WashingMachine, Toilet, ShelvingUnit,
    Mug, Plate, PottedPlant, FamilyPhotograph, Slipper,
    KitchenSink, Washbasin, BedsideCabinet, TableLamp, Television,
    Radiator, Rug, WallClock, LaundryBasket, TeddyBear,
    ShopShelf, ShopGondola, CheckoutCounter, CashRegister, ShopRefrigerator, StockCarton, ProductPacket,
    Workbench, ToolCabinet, Toolbox, PalletRack, WoodenPallet, PartsBin, ShippingCrate, HandTruck
};
inline constexpr std::array furnitureKinds{
    FurnitureKind::Sofa, FurnitureKind::DiningTable, FurnitureKind::Chair,
    FurnitureKind::Bed, FurnitureKind::KitchenCupboard, FurnitureKind::Pillow,
    FurnitureKind::Wardrobe, FurnitureKind::Refrigerator, FurnitureKind::Cooker,
    FurnitureKind::WashingMachine, FurnitureKind::Toilet, FurnitureKind::ShelvingUnit,
    FurnitureKind::Mug, FurnitureKind::Plate, FurnitureKind::PottedPlant,
    FurnitureKind::FamilyPhotograph, FurnitureKind::Slipper,
    FurnitureKind::KitchenSink, FurnitureKind::Washbasin, FurnitureKind::BedsideCabinet,
    FurnitureKind::TableLamp, FurnitureKind::Television, FurnitureKind::Radiator,
    FurnitureKind::Rug, FurnitureKind::WallClock, FurnitureKind::LaundryBasket,
    FurnitureKind::TeddyBear, FurnitureKind::ShopShelf, FurnitureKind::ShopGondola,
    FurnitureKind::CheckoutCounter, FurnitureKind::CashRegister, FurnitureKind::ShopRefrigerator,
    FurnitureKind::StockCarton, FurnitureKind::ProductPacket,
    FurnitureKind::Workbench, FurnitureKind::ToolCabinet, FurnitureKind::Toolbox,
    FurnitureKind::PalletRack, FurnitureKind::WoodenPallet, FurnitureKind::PartsBin,
    FurnitureKind::ShippingCrate, FurnitureKind::HandTruck
};
// Native prototypes travel by ID. Increment when their definitions change
// so clients with different compiled definitions fail the content handshake.
inline constexpr std::uint32_t furnitureCatalogVersion = 6;

// All native builders bind the acoustic sidecar to the prototype ID before
// placement or inventory transfers give individual items their own IDs.
Item makeFurnitureItem(const char* id, const char* name, int width, int height, ItemModelConfig model,
                       std::vector<std::string> tags = {"furniture"});

// Immutable, complete item definitions. Models use Y-up metres, rest on Y=0,
// and face +Z. Cushions belong to their furniture's rigid compound; the pillow
// is a separate item so it can be placed and moved independently.
const Item& furnitureItem(FurnitureKind kind);
} // namespace viewer
