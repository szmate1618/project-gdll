#include "furniture.hpp"
#include "household_furniture.hpp"
#include "household_clutter.hpp"
#include "home_fixtures.hpp"
#include "home_decor.hpp"
#include "shop_furniture.hpp"
#include "industrial_furniture.hpp"

#include <stdexcept>
#include <utility>

namespace viewer {
Item makeFurnitureItem(const char* id, const char* name, int width, int height, ItemModelConfig model,
                       std::vector<std::string> tags) {
    ItemInventoryConfig inventory;
    inventory.name = name;
    inventory.type = "equipment";
    inventory.width = width;
    inventory.height = height;
    inventory.acoustics = id;
    inventory.model = std::move(model);
    return Item(id, std::move(inventory), {}, std::move(tags));
}

namespace {
const glm::vec3 walnut{.29f, .18f, .11f};
const glm::vec3 oak{.50f, .34f, .19f};
const glm::vec3 sage{.39f, .47f, .39f};
const glm::vec3 sageLight{.47f, .56f, .46f};
const glm::vec3 cream{.82f, .79f, .67f};

void box(ItemModelConfig& model, const char* name, const char* material,
         glm::vec3 center, glm::vec3 size, glm::vec3 color, float mass) {
    ItemModelPart part;
    part.name = name;
    part.material = material;
    part.center = center;
    part.size = size;
    part.color = color;
    part.massKg = mass;
    model.parts.push_back(std::move(part));
    model.massKg += mass;
}

Item sofa() {
    ItemModelConfig model;
    model.massKg = 0;
    box(model, "front_left_foot", "wood", {-.80f,.075f,.30f}, {.08f,.15f,.08f}, walnut, .35f);
    box(model, "front_right_foot", "wood", {.80f,.075f,.30f}, {.08f,.15f,.08f}, walnut, .35f);
    box(model, "rear_left_foot", "wood", {-.80f,.075f,-.30f}, {.08f,.15f,.08f}, walnut, .35f);
    box(model, "rear_right_foot", "wood", {.80f,.075f,-.30f}, {.08f,.15f,.08f}, walnut, .35f);
    box(model, "base", "wood", {0,.23f,0}, {1.8f,.16f,.78f}, walnut, 10);
    box(model, "back_frame", "wood", {0,.555f,-.37f}, {1.8f,.49f,.10f}, walnut, 7);
    box(model, "left_arm", "wood", {-.875f,.47f,0}, {.15f,.32f,.78f}, walnut, 4);
    box(model, "right_arm", "wood", {.875f,.47f,0}, {.15f,.32f,.78f}, walnut, 4);
    box(model, "left_seat_cushion", "fiber", {-.395f,.385f,.035f}, {.77f,.15f,.62f}, sageLight, 3);
    box(model, "right_seat_cushion", "fiber", {.395f,.385f,.035f}, {.77f,.15f,.62f}, sageLight, 3);
    box(model, "left_back_cushion", "fiber", {-.395f,.64f,-.245f}, {.77f,.36f,.15f}, sage, 2);
    box(model, "right_back_cushion", "fiber", {.395f,.64f,-.245f}, {.77f,.36f,.15f}, sage, 2);
    return makeFurnitureItem("furniture_sofa", "Two-seat sofa", 10, 5, std::move(model));
}

Item diningTable() {
    ItemModelConfig model;
    model.massKg = 0;
    box(model, "tabletop", "wood", {0,.725f,0}, {1.50f,.07f,.85f}, oak, 12);
    box(model, "front_left_leg", "wood", {-.625f,.345f,.30f}, {.08f,.69f,.08f}, walnut, 1.1f);
    box(model, "front_right_leg", "wood", {.625f,.345f,.30f}, {.08f,.69f,.08f}, walnut, 1.1f);
    box(model, "rear_left_leg", "wood", {-.625f,.345f,-.30f}, {.08f,.69f,.08f}, walnut, 1.1f);
    box(model, "rear_right_leg", "wood", {.625f,.345f,-.30f}, {.08f,.69f,.08f}, walnut, 1.1f);
    box(model, "front_apron", "wood", {0,.63f,.31f}, {1.25f,.12f,.04f}, walnut, .8f);
    box(model, "rear_apron", "wood", {0,.63f,-.31f}, {1.25f,.12f,.04f}, walnut, .8f);
    box(model, "left_apron", "wood", {-.625f,.63f,0}, {.04f,.12f,.62f}, walnut, .45f);
    box(model, "right_apron", "wood", {.625f,.63f,0}, {.04f,.12f,.62f}, walnut, .45f);
    return makeFurnitureItem("furniture_dining_table", "Dining table", 8, 5, std::move(model));
}

Item chair() {
    ItemModelConfig model;
    model.massKg = 0;
    box(model, "seat", "wood", {0,.45f,0}, {.45f,.045f,.43f}, oak, 1.6f);
    box(model, "front_left_leg", "wood", {-.18f,.21375f,.16f}, {.055f,.4275f,.055f}, walnut, .45f);
    box(model, "front_right_leg", "wood", {.18f,.21375f,.16f}, {.055f,.4275f,.055f}, walnut, .45f);
    box(model, "left_back_post", "wood", {-.18f,.455f,-.1875f}, {.055f,.91f,.055f}, walnut, .65f);
    box(model, "right_back_post", "wood", {.18f,.455f,-.1875f}, {.055f,.91f,.055f}, walnut, .65f);
    box(model, "lower_back_slat", "wood", {0,.62f,-.1875f}, {.36f,.055f,.045f}, oak, .3f);
    box(model, "middle_back_slat", "wood", {0,.74f,-.1875f}, {.36f,.055f,.045f}, oak, .3f);
    box(model, "upper_back_slat", "wood", {0,.86f,-.1875f}, {.36f,.055f,.045f}, oak, .3f);
    return makeFurnitureItem("furniture_chair", "Wooden dining chair", 3, 5, std::move(model));
}

Item bed() {
    ItemModelConfig model;
    model.massKg = 0;
    box(model, "front_left_foot", "wood", {-.68f,.11f,.93f}, {.07f,.22f,.07f}, walnut, .6f);
    box(model, "front_right_foot", "wood", {.68f,.11f,.93f}, {.07f,.22f,.07f}, walnut, .6f);
    box(model, "rear_left_foot", "wood", {-.68f,.11f,-.93f}, {.07f,.22f,.07f}, walnut, .6f);
    box(model, "rear_right_foot", "wood", {.68f,.11f,-.93f}, {.07f,.22f,.07f}, walnut, .6f);
    box(model, "left_rail", "wood", {-.735f,.31f,0}, {.09f,.18f,2.0f}, walnut, 3);
    box(model, "right_rail", "wood", {.735f,.31f,0}, {.09f,.18f,2.0f}, walnut, 3);
    box(model, "headboard", "wood", {0,.56f,-1.025f}, {1.56f,.72f,.07f}, oak, 6);
    box(model, "footboard", "wood", {0,.36f,1.025f}, {1.56f,.32f,.07f}, oak, 3);
    box(model, "head_support", "wood", {0,.34f,-.75f}, {1.38f,.04f,.12f}, walnut, .45f);
    box(model, "upper_support", "wood", {0,.34f,-.25f}, {1.38f,.04f,.12f}, walnut, .45f);
    box(model, "lower_support", "wood", {0,.34f,.25f}, {1.38f,.04f,.12f}, walnut, .45f);
    box(model, "foot_support", "wood", {0,.34f,.75f}, {1.38f,.04f,.12f}, walnut, .45f);
    box(model, "mattress", "fiber", {0,.46f,0}, {1.38f,.20f,1.96f}, cream, 14);
    return makeFurnitureItem("furniture_bed", "Double bed", 8, 11, std::move(model));
}

Item kitchenCupboard() {
    ItemModelConfig model;
    model.massKg = 0;
    box(model, "plinth", "wood", {0,.05f,0}, {1.12f,.10f,.48f}, walnut, 2.5f);
    box(model, "left_side", "wood", {-.58f,.465f,0}, {.04f,.73f,.56f}, oak, 3.6f);
    box(model, "right_side", "wood", {.58f,.465f,0}, {.04f,.73f,.56f}, oak, 3.6f);
    box(model, "bottom", "wood", {0,.12f,0}, {1.12f,.04f,.56f}, oak, 2.8f);
    box(model, "back", "wood", {0,.47f,-.27f}, {1.12f,.70f,.02f}, oak, 2.5f);
    box(model, "divider", "wood", {0,.48f,0}, {.035f,.70f,.54f}, oak, 2.3f);
    box(model, "left_shelf", "wood", {-.288f,.48f,0}, {.535f,.03f,.52f}, oak, .8f);
    box(model, "right_shelf", "wood", {.288f,.48f,0}, {.535f,.03f,.52f}, oak, .8f);
    box(model, "left_door", "wood", {-.2925f,.475f,.285f}, {.565f,.69f,.035f}, sage, 3);
    box(model, "right_door", "wood", {.2925f,.475f,.285f}, {.565f,.69f,.035f}, sage, 3);
    box(model, "countertop", "wood", {0,.865f,0}, {1.24f,.07f,.64f}, cream, 7);
    const glm::vec3 brass{.58f,.45f,.24f};
    box(model, "left_handle", "steel", {-.055f,.63f,.32f}, {.015f,.13f,.035f}, brass, .08f);
    box(model, "right_handle", "steel", {.055f,.63f,.32f}, {.015f,.13f,.035f}, brass, .08f);
    return makeFurnitureItem("furniture_kitchen_cupboard", "Kitchen cupboard", 6, 5, std::move(model));
}

Item pillow() {
    ItemModelConfig model;
    model.massKg = 0;
    box(model, "pillow", "fiber", {0,.06f,0}, {.60f,.12f,.40f}, {.87f,.85f,.76f}, .65f);
    return makeFurnitureItem("furniture_pillow", "Pillow", 3, 2, std::move(model));
}
} // namespace

const Item& furnitureItem(FurnitureKind kind) {
    switch (kind) {
    case FurnitureKind::Sofa: { static const auto value = sofa(); return value; }
    case FurnitureKind::DiningTable: { static const auto value = diningTable(); return value; }
    case FurnitureKind::Chair: { static const auto value = chair(); return value; }
    case FurnitureKind::Bed: { static const auto value = bed(); return value; }
    case FurnitureKind::KitchenCupboard: { static const auto value = kitchenCupboard(); return value; }
    case FurnitureKind::Pillow: { static const auto value = pillow(); return value; }
    case FurnitureKind::Wardrobe: { static const auto value = household_furniture::makeWardrobe(); return value; }
    case FurnitureKind::Refrigerator: { static const auto value = household_furniture::makeRefrigerator(); return value; }
    case FurnitureKind::Cooker: { static const auto value = household_furniture::makeCooker(); return value; }
    case FurnitureKind::WashingMachine: { static const auto value = household_furniture::makeWashingMachine(); return value; }
    case FurnitureKind::Toilet: { static const auto value = household_furniture::makeToilet(); return value; }
    case FurnitureKind::ShelvingUnit: { static const auto value = household_furniture::makeShelvingUnit(); return value; }
    case FurnitureKind::Mug: { static const auto value = household_clutter::mug(); return value; }
    case FurnitureKind::Plate: { static const auto value = household_clutter::plate(); return value; }
    case FurnitureKind::PottedPlant: { static const auto value = household_clutter::pottedPlant(); return value; }
    case FurnitureKind::FamilyPhotograph: { static const auto value = household_clutter::familyPhotograph(); return value; }
    case FurnitureKind::Slipper: { static const auto value = household_clutter::slipper(); return value; }
    case FurnitureKind::KitchenSink: { static const auto value = home_fixtures::kitchenSink(); return value; }
    case FurnitureKind::Washbasin: { static const auto value = home_fixtures::washbasin(); return value; }
    case FurnitureKind::BedsideCabinet: { static const auto value = home_fixtures::bedsideCabinet(); return value; }
    case FurnitureKind::TableLamp: { static const auto value = home_decor::tableLamp(); return value; }
    case FurnitureKind::Television: { static const auto value = home_decor::television(); return value; }
    case FurnitureKind::Radiator: { static const auto value = home_fixtures::radiator(); return value; }
    case FurnitureKind::Rug: { static const auto value = home_decor::rug(); return value; }
    case FurnitureKind::WallClock: { static const auto value = home_fixtures::wallClock(); return value; }
    case FurnitureKind::LaundryBasket: { static const auto value = home_decor::laundryBasket(); return value; }
    case FurnitureKind::TeddyBear: { static const auto value = home_decor::teddyBear(); return value; }
    case FurnitureKind::ShopShelf: { static const auto value = shop_furniture::shelf(); return value; }
    case FurnitureKind::ShopGondola: { static const auto value = shop_furniture::gondola(); return value; }
    case FurnitureKind::CheckoutCounter: { static const auto value = shop_furniture::checkoutCounter(); return value; }
    case FurnitureKind::CashRegister: { static const auto value = shop_furniture::cashRegister(); return value; }
    case FurnitureKind::ShopRefrigerator: { static const auto value = shop_furniture::refrigerator(); return value; }
    case FurnitureKind::StockCarton: { static const auto value = shop_furniture::stockCarton(); return value; }
    case FurnitureKind::ProductPacket: { static const auto value = shop_furniture::productPacket(); return value; }
    case FurnitureKind::Workbench: { static const auto value = industrial_furniture::workbench(); return value; }
    case FurnitureKind::ToolCabinet: { static const auto value = industrial_furniture::toolCabinet(); return value; }
    case FurnitureKind::Toolbox: { static const auto value = industrial_furniture::toolbox(); return value; }
    case FurnitureKind::PalletRack: { static const auto value = industrial_furniture::palletRack(); return value; }
    case FurnitureKind::WoodenPallet: { static const auto value = industrial_furniture::woodenPallet(); return value; }
    case FurnitureKind::PartsBin: { static const auto value = industrial_furniture::partsBin(); return value; }
    case FurnitureKind::ShippingCrate: { static const auto value = industrial_furniture::shippingCrate(); return value; }
    case FurnitureKind::HandTruck: { static const auto value = industrial_furniture::handTruck(); return value; }
    }
    throw std::invalid_argument("Unknown furniture kind");
}
} // namespace viewer
