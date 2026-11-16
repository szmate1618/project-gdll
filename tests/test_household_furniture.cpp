#include "household_furniture.hpp"
#include "inventory/item_mass.hpp"
#include "item_model_geometry.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
bool solid(const viewer::Item& item, glm::vec3 point) {
    for (const auto& part : item.inventory().model.parts) {
        const auto local = glm::inverse(part.rotation)*(point-part.center);
        if (glm::all(glm::lessThanEqual(glm::abs(local),part.size*.5f))) return true;
    }
    return false;
}
glm::vec3 dimensions(const viewer::Item& item) {
    const auto bounds = viewer::itemModelBounds(item.inventory().model);
    return bounds.maximum-bounds.minimum;
}

void validNativeModels() {
    using namespace viewer::household_furniture;
    const std::array<viewer::Item,6> items{{makeWardrobe(),makeRefrigerator(),makeCooker(),
        makeWashingMachine(),makeToilet(),makeShelvingUnit()}};
    std::set<std::string> ids;
    for (const auto& item : items) {
        require(ids.insert(item.id()).second && !item.custom() && item.prototype()==item.id() && item.hasTag("furniture"),
            "Domestic furniture must have distinct native prototypes");
        const auto& config = item.inventory().model;
        require(config.mesh.empty() && !config.parts.empty() && config.parts.size()<=64,
            "Domestic furniture must use bounded primitive compounds");
        double mass = 0;
        for (const auto value : viewer::itemPartMasses(config)) mass += value;
        require(std::abs(mass-config.massKg)<.001,"Domestic furniture part masses must agree with its body");
        for (const auto& part : config.parts)
            require(part.shape==viewer::ItemModelShape::Box && part.massKg && *part.massKg>0,
                "Every visible domestic component must be a weighted physical box");
        // Invoke the shared bounds/rotation/component validation used when a
        // native prop is later edited or transferred as a complete custom item.
        (void)item.withModel(config);
        const auto model = viewer::buildItemModel(config);
        require(std::abs(model.boundsMin.y)<1e-5f && model.images.empty() && model.textures.empty(),
            "Domestic models must stand on Y=0 and use no image resources");
    }
}

void scaleAndClearances() {
    using namespace viewer::household_furniture;
    const auto wardrobe = makeWardrobe();
    const auto wardrobeSize = dimensions(wardrobe);
    require(wardrobeSize.x>1.1f && wardrobeSize.x<1.4f && wardrobeSize.y>1.9f && wardrobeSize.y<2.2f,
        "A wardrobe must retain adult storage scale");
    const auto refrigerator = makeRefrigerator();
    const auto refrigeratorSize = dimensions(refrigerator);
    require(refrigeratorSize.x>.55f && refrigeratorSize.x<.75f && refrigeratorSize.y>1.6f && refrigeratorSize.y<1.9f,
        "A refrigerator must match ordinary kitchen appliance dimensions");
    require(!solid(refrigerator,{0,1.26f,.32f}) && solid(refrigerator,{0,1.48f,.32f}),
        "A refrigerator must visibly separate its freezer and lower door");
    const auto cookerSize = dimensions(makeCooker());
    require(cookerSize.y>.85f && cookerSize.y<1.f && cookerSize.x>.55f && cookerSize.x<.7f,
        "The freestanding cooker must match domestic counter scale");
    const auto machineSize = dimensions(makeWashingMachine());
    require(machineSize.y>.8f && machineSize.y<.95f && machineSize.x>.55f && machineSize.x<.7f,
        "The washing machine must fit a normal utility-room footprint");

    const auto toilet = makeToilet();
    require(!solid(toilet,{0,.44f,.08f}) && !solid(toilet,{0,.35f,.08f}) &&
            solid(toilet,{0,.28f,.08f}) && solid(toilet,{.185f,.445f,.08f}),
        "The toilet needs an open seat and bowl above its solid bottom");
    const auto toiletSize = dimensions(toilet);
    require(toiletSize.y>.75f && toiletSize.y<.95f && toiletSize.x>.35f && toiletSize.x<.55f,
        "The toilet must keep an adult seat and cistern scale");

    const auto shelf = makeShelvingUnit();
    require(!solid(shelf,{0,.45f,0}) && !solid(shelf,{0,.95f,0}) && !solid(shelf,{0,1.45f,0}),
        "A freestanding shelf must preserve usable open bays");
    for (const float top : {.20f,.70f,1.20f,1.80f})
        require(solid(shelf,{0,top-.01f,0}),"Each shelf board must offer a solid support surface");
    std::set<std::string> surfaces;
    for (const auto& part : shelf.inventory().model.parts)
        if (part.name.rfind("shelf_",0)==0) surfaces.insert(part.name);
    require(surfaces==std::set<std::string>{"shelf_lower","shelf_middle","shelf_upper","shelf_top"},
        "Loose household items need stable named shelf surfaces");
    const auto shelfSize = dimensions(shelf);
    require(shelfSize.y>1.7f && shelfSize.y<1.9f && shelfSize.x>.95f && shelfSize.z>.4f,
        "The shelf must be a stable floor-standing unit");
}
}

int main() {
    try {
        validNativeModels();
        scaleAndClearances();
        std::cout << "Household furniture model checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
