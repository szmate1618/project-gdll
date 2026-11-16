#include "shop_furniture.hpp"
#include "inventory/item_mass.hpp"
#include "item_model_geometry.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}
bool close(float a,float b) { return std::abs(a-b)<1e-5f; }
bool solid(const viewer::Item& item,glm::vec3 point) {
    for (const auto& part:item.inventory().model.parts) {
        const auto local=glm::inverse(part.rotation)*(point-part.center);
        if (glm::all(glm::lessThanEqual(glm::abs(local),part.size*.5f))) return true;
    }
    return false;
}
const viewer::ItemModelPart& part(const viewer::Item& item,const std::string& name) {
    const auto& parts=item.inventory().model.parts;
    const auto found=std::find_if(parts.begin(),parts.end(),[&](const auto& value) { return value.name==name; });
    if (found==parts.end()) throw std::runtime_error("Missing shop support part: "+name);
    return *found;
}
float supportTop(const viewer::Item& item,const std::string& name) {
    const auto& surface=part(item,name);
    require(close(surface.rotation.w,1) && close(glm::length(glm::vec3(surface.rotation.x,surface.rotation.y,surface.rotation.z)),0),
        "Named shelf and counter surfaces must be level physical boxes");
    return surface.center.y+surface.size.y*.5f;
}
glm::vec3 dimensions(const viewer::Item& item) {
    const auto bounds=viewer::itemModelBounds(item.inventory().model);
    return bounds.maximum-bounds.minimum;
}

void nativeContracts() {
    using namespace viewer::shop_furniture;
    const std::array<viewer::Item,7> items{{shelf(),gondola(),checkoutCounter(),cashRegister(),refrigerator(),stockCarton(),productPacket()}};
    std::set<std::string> ids;
    for (const auto& item:items) {
        require(ids.insert(item.id()).second && !item.custom() && !item.crafted() && item.prototype()==item.id() && item.hasTag("furniture"),
            "Shop items must have distinct native furniture prototypes");
        const auto& model=item.inventory().model;
        require(!model.parts.empty() && model.parts.size()<=64 && model.mesh.empty(),
            "Shop geometry must remain a bounded compound of primitive parts");
        std::set<std::string> names;
        for (const auto& value:model.parts)
            require(value.shape==viewer::ItemModelShape::Box && value.massKg && *value.massKg>0 && names.insert(value.name).second,
                "Shop parts must be uniquely named, weighted physical boxes");
        double mass=0;
        for (const auto value:viewer::itemPartMasses(model)) mass+=value;
        require(std::abs(mass-model.massKg)<.001,"Shop part masses must agree with the body total");
        (void)item.withModel(model);
        const auto rendered=viewer::buildItemModel(model);
        require(close(rendered.boundsMin.y,0) && rendered.images.empty() && rendered.textures.empty(),
            "Shop models must rest on Y=0 without image resources");
    }
}

void openShelves() {
    using namespace viewer::shop_furniture;
    const auto rack=shelf(), aisle=gondola();
    const auto rackSize=dimensions(rack), aisleSize=dimensions(aisle);
    require(rackSize.x>1.15f && rackSize.x<1.25f && rackSize.y>1.75f && rackSize.y<1.85f && rackSize.z<.45f,
        "Wall shelving must fit a shallow retail wall footprint");
    require(aisleSize.x>1.20f && aisleSize.x<1.30f && aisleSize.y>1.45f && aisleSize.y<1.55f && aisleSize.z>.75f && aisleSize.z<.85f,
        "A gondola must retain two usable sides at ordinary aisle height");
    for (const float y:{.40f,.90f,1.38f})
        require(!solid(rack,{0,y,.08f}),"Wall rack bays must stay physically open for separate goods");
    require(solid(rack,{0,.90f,-.1925f}),"A wall rack needs a real solid back panel");
    for (const float side:{-1.f,1.f}) for (const float y:{.35f,.75f,1.15f})
        require(!solid(aisle,{0,y,side*.205f}),"Both gondola faces must have open stocking bays");
    require(solid(aisle,{0,.75f,0}),"The two gondola faces need a solid central spine");
    const std::array<const char*,4> levels{{"lower","middle","upper","top"}};
    const std::array<float,4> rackTops{{.18f,.65f,1.12f,1.59f}}, aisleTops{{.16f,.56f,.96f,1.36f}};
    for (std::size_t i=0;i<levels.size();++i) {
        require(close(supportTop(rack,std::string("shelf_")+levels[i]),rackTops[i]),
            "Wall rack named boards must retain stable stocking heights");
        for (const auto* side:{"front_shelf_","back_shelf_"})
            require(close(supportTop(aisle,std::string(side)+levels[i]),aisleTops[i]),
                "Each gondola face needs independent, level stocking boards");
    }
}

void checkoutAndColdStorage() {
    using namespace viewer::shop_furniture;
    const auto counter=checkoutCounter(), terminal=cashRegister(), fridge=refrigerator();
    require(close(supportTop(counter,"countertop"),.95f) && close(supportTop(counter,"conveyor"),.962f) &&
            close(supportTop(counter,"register_top"),.975f),
        "Checkout supports must distinguish the conveyor, counter and register pad");
    require(!solid(counter,{-.30f,.50f,-.15f}) && solid(counter,{.51f,.50f,-.15f}),
        "The checkout must retain cashier-side space next to its register cabinet");
    require(solid(counter,{-.24f,.961f,0}) && !solid(counter,{-.24f,1.02f,0}),
        "The conveyor must be a solid clear surface for separately movable goods");
    const auto terminalSize=dimensions(terminal);
    const auto& pad=part(counter,"register_top");
    require(terminalSize.x+.04f<pad.size.x && terminalSize.z+.04f<pad.size.z && terminalSize.y>.25f && terminalSize.y<.40f,
        "The separate register must fit on its actual checkout pad with clearance");
    require(part(terminal,"keypad").rotation.w<1 && part(terminal,"display_face").center.z>part(terminal,"display_frame").center.z,
        "The register needs a sloped keypad and visible operator-facing display");
    const auto fridgeSize=dimensions(fridge);
    require(fridgeSize.x>.85f && fridgeSize.x<.95f && fridgeSize.y>1.85f && fridgeSize.y<1.95f && fridgeSize.z>.60f && fridgeSize.z<.70f,
        "The open-front refrigerator must retain compact retail dimensions");
    for (const float y:{.50f,.95f,1.35f,1.70f})
        require(!solid(fridge,{0,y,.28f}),"The shop refrigerator must have an open customer face without a fake glass collider");
    require(solid(fridge,{0,.90f,-.3025f}) && solid(fridge,{0,.10f,0}),
        "The open refrigerator still needs its physical back and compressor base");
    const std::array<const char*,4> levels{{"lower","middle","upper","top"}};
    const std::array<float,4> heights{{.32f,.73f,1.14f,1.55f}};
    for (std::size_t i=0;i<levels.size();++i)
        require(close(supportTop(fridge,std::string("shelf_")+levels[i]),heights[i]),
            "The refrigerator needs stable named surfaces for independent products");
}

void looseStock() {
    using namespace viewer::shop_furniture;
    const auto carton=stockCarton(), packet=productPacket();
    const auto cartonSize=dimensions(carton), packetSize=dimensions(packet);
    require(close(cartonSize.x,.36f) && close(cartonSize.y,.26f) && close(cartonSize.z,.26f),
        "Stock cartons must remain compact independent parcels for back-room storage");
    require(close(packetSize.x,.12f) && close(packetSize.y,.20f) && close(packetSize.z,.075f),
        "Packaged goods must fit multiple units on the retail shelf boards");
    require(packet.inventory().model.massKg>=.18f && packet.inventory().model.massKg<=.5f &&
            carton.inventory().model.massKg<10,
        "Loose shop stock must remain reasonably light physical objects");
    require(part(packet,"front_label").center.z>0 && part(carton,"shipping_label").center.z>0,
        "Loose stock labels must share the +Z front convention");
    const auto rack=shelf();
    const auto& surface=part(rack,"shelf_middle");
    require(packetSize.x*4+.05f<surface.size.x && packetSize.z+.05f<surface.size.z,
        "A shelf must physically support a readable row of separate product packets");
}
}

int main() {
    try {
        nativeContracts(); openShelves(); checkoutAndColdStorage(); looseStock();
        std::cout << "Shop furniture primitive, stocking and support checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
