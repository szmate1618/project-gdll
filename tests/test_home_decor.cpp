#include "home_decor.hpp"
#include "inventory/item_mass.hpp"
#include "item_model_geometry.hpp"

#include <algorithm>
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
const viewer::ItemModelPart& part(const viewer::Item& item, const char* name) {
    const auto& parts = item.inventory().model.parts;
    const auto found = std::find_if(parts.begin(),parts.end(),[&](const auto& component) { return component.name==name; });
    require(found!=parts.end(),"Decoration is missing its recognizable component");
    return *found;
}

void nativeBoxModels() {
    const std::array items{viewer::home_decor::tableLamp(),viewer::home_decor::television(),
        viewer::home_decor::rug(),viewer::home_decor::laundryBasket(),viewer::home_decor::teddyBear()};
    std::set<std::string> ids;
    for (const auto& item : items) {
        const auto& model = item.inventory().model;
        require(!item.custom() && item.prototype()==item.id() && item.hasTag("furniture") &&
                ids.insert(item.id()).second && !item.inventory().stackable,
            "Home decorations must remain distinct native item prototypes");
        require(model.mesh.empty() && !model.parts.empty() && model.parts.size()<=64,
            "Home decorations must render their physical primitives directly");
        const auto masses = viewer::itemPartMasses(model);
        float total = 0;
        std::set<std::string> names;
        for (std::size_t i = 0; i < model.parts.size(); ++i) {
            const auto& component = model.parts[i];
            require(component.shape==viewer::ItemModelShape::Box && component.massKg && *component.massKg>0 &&
                    names.insert(component.name).second && std::abs(glm::length(component.rotation)-1)<1e-5f,
                "Decorations need named, weighted box parts with valid orientations");
            total += masses[i];
        }
        require(std::abs(total-model.massKg)<1e-5f && total>0 && total<30,
            "Decoration component masses must sum to a plausible total");
        const auto rendered = viewer::buildItemModel(model);
        require(rendered.images.empty() && rendered.textures.empty() && std::abs(rendered.boundsMin.y)<1e-5f &&
                rendered.primitives.size()==model.parts.size(),
            "Decorations must rest at Y=0 and match physical parts without textures");
    }
}

void recognizableAndUsableShapes() {
    const auto lamp = viewer::home_decor::tableLamp();
    const auto lampBounds = viewer::itemModelBounds(lamp.inventory().model);
    require(lampBounds.maximum.y>.35f && lampBounds.maximum.y<.45f &&
            solid(lamp,{0,.011f,0}) && solid(lamp,{0,.10f,0}) && !solid(lamp,{0,.34f,0}),
        "The lamp needs a stable base, stem and hollow box shade at tabletop scale");
    const auto television = viewer::home_decor::television();
    const auto tvBounds = viewer::itemModelBounds(television.inventory().model);
    const auto& screen = part(television,"screen");
    require(screen.center.z>0 && screen.color.r<.08f && screen.color.g<.08f && screen.color.b<.08f &&
            tvBounds.minimum.z<-.18f && tvBounds.maximum.x-tvBounds.minimum.x>.55f &&
            solid(television,{0,.02f,0}),
        "The old television must have an off black screen at +Z and a deep housing on a real base");
    const auto rug = viewer::home_decor::rug();
    const auto rugBounds = viewer::itemModelBounds(rug.inventory().model);
    require(rugBounds.maximum.y>=.012f && rugBounds.maximum.y<.021f &&
            rugBounds.maximum.x-rugBounds.minimum.x>1.5f && rugBounds.maximum.z-rugBounds.minimum.z>2,
        "The rug must be room-sized while remaining thin enough to walk across");
    require(solid(rug,{.74f,.006f,1.05f}) && solid(rug,{0,.013f,0}) && !solid(rug,{0,.03f,0}),
        "The rug pattern must remain attached to a complete thin supporting base");
    const auto basket = viewer::home_decor::laundryBasket();
    require(solid(basket,{0,.01f,0}) && !solid(basket,{0,.20f,0}) && !solid(basket,{0,.395f,0}) &&
            !solid(basket,{0,.145f,.159f}) && solid(basket,{0,.19f,.159f}),
        "The laundry basket must have a real open interior and gaps between its wall slats");
    const auto bear = viewer::home_decor::teddyBear();
    const auto bearBounds = viewer::itemModelBounds(bear.inventory().model);
    glm::vec3 centerOfMass(0);
    for (const auto& component : bear.inventory().model.parts) centerOfMass += component.center*(*component.massKg);
    centerOfMass /= bear.inventory().model.massKg;
    require(bearBounds.maximum.y>.28f && bearBounds.maximum.y<.36f &&
            solid(bear,{centerOfMass.x,.01f,centerOfMass.z}),
        "A seated toy bear must balance its mass over its actual seat and feet");
    require(part(bear,"head").center.y>part(bear,"body").center.y &&
            part(bear,"left_ear").center.y>part(bear,"head").center.y &&
            part(bear,"nose").center.z>part(bear,"head").center.z,
        "The bear needs a recognizable head, ears and forward muzzle");
}
}

int main() {
    try {
        nativeBoxModels(); recognizableAndUsableShapes();
        std::cout << "Home decoration geometry checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
