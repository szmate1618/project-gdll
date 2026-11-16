#include "household_clutter.hpp"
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
        const auto local = glm::conjugate(part.rotation)*(point-part.center);
        if (glm::all(glm::lessThanEqual(glm::abs(local),part.size*.5f))) return true;
    }
    return false;
}

void nativeBoxModels() {
    const std::array items{viewer::household_clutter::mug(),viewer::household_clutter::plate(),
        viewer::household_clutter::pottedPlant(),viewer::household_clutter::familyPhotograph(),
        viewer::household_clutter::slipper()};
    std::set<std::string> ids;
    for (const auto& item : items) {
        require(!item.custom() && item.prototype()==item.id() && ids.insert(item.id()).second &&
                item.hasTag("furniture") && !item.inventory().stackable,
            "Household objects must be distinct native prototypes with ordinary instance ownership");
        const auto& config = item.inventory().model;
        require(config.mesh.empty() && !config.parts.empty() && config.parts.size()<=64,
            "Household models must use their physical primitive parts directly");
        const auto masses = viewer::itemPartMasses(config);
        float total = 0;
        std::set<std::string> names;
        for (std::size_t i = 0; i < config.parts.size(); ++i) {
            const auto& part = config.parts[i];
            require(part.shape==viewer::ItemModelShape::Box && part.massKg && *part.massKg>0 &&
                    names.insert(part.name).second && std::abs(glm::length(part.rotation)-1)<1e-5f,
                "Every household component must be a named, weighted physical box");
            total += masses[i];
        }
        require(std::abs(total-config.massKg)<1e-5f && total>0 && total<3,
            "Small household objects need plausible complete component masses");
        const auto model = viewer::buildItemModel(config);
        require(model.textures.empty() && model.images.empty() && std::abs(model.boundsMin.y)<1e-5f,
            "Household objects must stand at Y=0 without texture dependencies");
        require(model.primitives.size()==config.parts.size(),
            "Household rendering must preserve the physical compound geometry");
        for (std::size_t i = 0; i < config.parts.size(); ++i) {
            const auto& part = config.parts[i];
            for (const auto& vertex : model.primitives[i].vertices) {
                const auto corner = glm::conjugate(part.rotation)*(vertex.position-part.center);
                require(glm::all(glm::lessThan(glm::abs(glm::abs(corner)-part.size*.5f),glm::vec3(1e-5f))),
                    "Rendered household surfaces must match the oriented collision boxes");
            }
        }
    }
}

void usableDomesticShapes() {
    const auto mug = viewer::household_clutter::mug();
    require(solid(mug,{0,.004f,0}) && !solid(mug,{0,.06f,0}) && solid(mug,{.037f,.06f,0}),
        "A mug must have a solid bottom and an open interior");
    require(!solid(mug,{.060f,.055f,0}) && solid(mug,{.074f,.055f,0}),
        "A mug handle must preserve its grip opening");
    const auto plate = viewer::household_clutter::plate();
    require(solid(plate,{0,.004f,0}) && !solid(plate,{0,.016f,0}) && solid(plate,{0,.016f,.113f}),
        "A dinner plate needs a solid base below its raised rim");
    const auto plant = viewer::household_clutter::pottedPlant();
    const auto plantBounds = viewer::itemModelBounds(plant.inventory().model);
    require(plantBounds.maximum.y>.38f && plantBounds.maximum.y<.50f &&
            solid(plant,{0,.145f,0}) && solid(plant,{0,.25f,0}),
        "A tabletop houseplant must have pot soil and a connected upright stem");
    const auto photograph = viewer::household_clutter::familyPhotograph();
    const auto photographBounds = viewer::itemModelBounds(photograph.inventory().model);
    require(photographBounds.maximum.y>.20f && photographBounds.maximum.y<.25f &&
            photographBounds.minimum.z<-.09f && solid(photograph,{0,.005f,-.085f}),
        "A photograph must stand independently on its frame and rear support");
    require(solid(photograph,{-.037f,.140f,.012f}) && solid(photograph,{.001f,.101f,.014f}),
        "The framed picture must retain the colored adult and child shapes");
    const auto slipper = viewer::household_clutter::slipper();
    const auto slipperBounds = viewer::itemModelBounds(slipper.inventory().model);
    const auto size = slipperBounds.maximum-slipperBounds.minimum;
    require(size.z>.24f && size.z<.30f && size.x>.09f && size.x<.13f && size.y<.10f,
        "A single house slipper must fit an adult foot at world scale");
    require(solid(slipper,{0,.008f,-.08f}) && !solid(slipper,{0,.05f,-.08f}) &&
            !solid(slipper,{0,.037f,.08f}) && solid(slipper,{0,.062f,.075f}),
        "A slipper must retain its sole, open heel and hollow covered toe");
}
}

int main() {
    try {
        nativeBoxModels(); usableDomesticShapes();
        std::cout << "Household clutter geometry checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
