#include "industrial_furniture.hpp"
#include "inventory/item_mass.hpp"
#include "item_model_geometry.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
void require(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}
bool close(float a,float b) { return std::abs(a-b)<1e-5f; }
const viewer::ItemModelPart& part(const viewer::Item& item,std::string_view name) {
    const auto& parts=item.inventory().model.parts;
    const auto found=std::find_if(parts.begin(),parts.end(),[&](const auto& value) { return value.name==name; });
    if (found==parts.end()) throw std::runtime_error("Missing industrial support: "+std::string(name));
    return *found;
}
bool solid(const viewer::Item& item,glm::vec3 point) {
    for (const auto& value:item.inventory().model.parts) {
        const auto local=glm::inverse(value.rotation)*(point-value.center);
        if (glm::all(glm::lessThanEqual(glm::abs(local),value.size*.5f))) return true;
    }
    return false;
}
float supportTop(const viewer::Item& item,std::string_view name) {
    const auto& support=part(item,name);
    require(close(support.rotation.w,1) && close(glm::length(glm::vec3(support.rotation.x,support.rotation.y,support.rotation.z)),0),
        "Industrial stocking boards must be level physical boxes");
    return support.center.y+support.size.y*.5f;
}
glm::vec3 size(const viewer::Item& item) {
    const auto bounds=viewer::itemModelBounds(item.inventory().model);
    return bounds.maximum-bounds.minimum;
}

void nativeContracts() {
    using namespace viewer::industrial_furniture;
    const std::array<viewer::Item,8> items{{workbench(),toolCabinet(),toolbox(),palletRack(),woodenPallet(),partsBin(),shippingCrate(),handTruck()}};
    std::set<std::string> ids;
    for (const auto& item:items) {
        require(ids.insert(item.id()).second && !item.custom() && item.prototype()==item.id() && item.hasTag("furniture"),
            "Industrial furniture must use distinct native prototypes");
        const auto& model=item.inventory().model;
        require(!model.parts.empty() && model.parts.size()<=64 && model.mesh.empty(),
            "Industrial geometry must remain a bounded primitive compound");
        std::set<std::string> names;
        for (const auto& value:model.parts)
            require(value.shape==viewer::ItemModelShape::Box && value.massKg && *value.massKg>0 && names.insert(value.name).second,
                "Industrial parts must be uniquely named weighted boxes");
        double mass=0;
        for (const auto value:viewer::itemPartMasses(model)) mass+=value;
        require(std::abs(mass-model.massKg)<.001,"Industrial part masses must agree with their compound body");
        (void)item.withModel(model);
        const auto rendered=viewer::buildItemModel(model);
        require(close(rendered.boundsMin.y,0) && rendered.images.empty() && rendered.textures.empty(),
            "Industrial models must rest on Y=0 without image resources");
    }
}

void workshopSupports() {
    using namespace viewer::industrial_furniture;
    const auto bench=workbench(), cabinet=toolCabinet(), tools=toolbox(), bin=partsBin();
    const auto benchSize=size(bench), cabinetSize=size(cabinet), toolboxSize=size(tools), binSize=size(bin);
    require(close(benchSize.x,1.8f) && close(benchSize.y,.9f) && close(benchSize.z,.7f),
        "A workshop bench must retain its practical working dimensions");
    require(close(supportTop(bench,"worktop"),.9f) && close(supportTop(cabinet,"cabinet_top"),1.0f),
        "Workbench and cabinet tops must support independent tools at their advertised heights");
    require(cabinetSize.x<=.8f+.001f && cabinetSize.y<=1.0f+.001f && cabinetSize.z<.54f,
        "Tool cabinets must fit ordinary shallow wall storage positions");
    require(!solid(bench,{0,.55f,.15f}) && solid(bench,{0,.865f,.15f}),
        "Workbench legroom must remain physically open below a solid worktop");
    const auto& surface=part(bench,"worktop");
    require(toolboxSize.x+binSize.x+.15f<surface.size.x &&
            std::max(toolboxSize.z,binSize.z)+.10f<surface.size.z,
        "A bench must fit a separate toolbox and parts bin with room to work");
    require(close(toolboxSize.x,.45f) && close(toolboxSize.y,.25f) && close(toolboxSize.z,.25f),
        "The toolbox must remain portable and fit its worktop placement footprint");
    require(!solid(tools,{0,.225f,0}) && solid(tools,{0,.2425f,0}),
        "The toolbox handle must have a real finger gap below its grip");
    require(!solid(bin,{0,.12f,.10f}) && solid(bin,{0,.01f,0}) && solid(bin,{0,.06f,.19f}),
        "Parts bins need open access above a physical bottom and short front lip");
    require(tools.inventory().model.massKg<8 && bin.inventory().model.massKg<2 &&
            bench.inventory().model.massKg>25 && cabinet.inventory().model.massKg>25,
        "Portable contents and heavy workshop fixtures must have distinct physical weights");
}

void warehouseSupports() {
    using namespace viewer::industrial_furniture;
    const auto rack=palletRack(), pallet=woodenPallet(), crate=shippingCrate();
    const auto rackSize=size(rack), palletSize=size(pallet), crateSize=size(crate);
    require(close(rackSize.x,2.2f) && close(rackSize.y,2.4f) && close(rackSize.z,1.1f),
        "A pallet rack must retain warehouse scale and a predictable row footprint");
    const std::array<const char*,3> boards{{"shelf_lower","shelf_middle","shelf_upper"}};
    const std::array<float,3> tops{{.23f,1.01f,1.79f}};
    for (std::size_t level=0;level<boards.size();++level) {
        require(close(supportTop(rack,boards[level]),tops[level]),
            "Warehouse rack decks need stable named heights for independent stock");
        const auto& support=part(rack,boards[level]);
        require(crateSize.x+.10f<support.size.x && crateSize.z+.10f<support.size.z,
            "Shipping crates must fit the actual rack boards with edge clearance");
    }
    for (const float y:{.55f,1.32f,2.12f}) for (const float z:{-.3f,.3f})
        require(!solid(rack,{0,y,z}),"Warehouse rack bays must remain open, without an invisible full-body collider");
    require(close(palletSize.x,1.2f) && close(palletSize.y,.144f) && close(palletSize.z,.8f) &&
            close(supportTop(pallet,"pallet_deck"),.144f),
        "Pallets must expose a real usable deck at their documented height");
    require(!solid(pallet,{-.25f,.065f,0}) && !solid(pallet,{.25f,.065f,0}),
        "Pallet fork channels must remain physically open between the runners");
    require(!solid(pallet,{.20f,.133f,.22f}) && solid(pallet,{.20f,.133f,0}),
        "Pallet deck gaps must agree with the separate visible boards");
    for (const float x:{-.30f,.30f}) for (const float z:{-.28f,.28f})
        require(solid(pallet,{x,.133f,z}),"A broad crate must have real deck support beneath all four corners");
    require(close(crateSize.x,.8f) && close(crateSize.y,.7f) && close(crateSize.z,.65f),
        "Shipping crates must fit a pallet while remaining separate movable bodies");
    require(crate.inventory().model.parts.size()==5 && solid(crate,{0,.01f,0}) &&
            !solid(crate,{0,crateSize.y*.5f,0}) && !solid(crate,{0,crateSize.y-.01f,0}),
        "A shipping crate needs a solid bottom, open interior and no attached lid");
    for (const float side:{-1.f,1.f})
        require(solid(crate,{side*(crateSize.x*.5f-.01f),crateSize.y*.5f,0}) &&
                solid(crate,{0,crateSize.y*.5f,side*(crateSize.z*.5f-.01f)}),
            "All four sides must contain physical panels");
    require(pallet.inventory().model.massKg<18 && rack.inventory().model.massKg>50 && crate.inventory().model.massKg>18,
        "Warehouse fixtures and loaded crates must remain heavier than an empty pallet");
}

void handTruckFootprint() {
    const auto truck=viewer::industrial_furniture::handTruck();
    const auto dimensions=size(truck);
    require(close(dimensions.x,.5f) && close(dimensions.y,1.2f) && close(dimensions.z,.5f),
        "Hand trucks must retain a compact freestanding footprint");
    require(solid(truck,{0,.02f,.15f}) && !solid(truck,{0,.50f,.10f}),
        "A hand truck needs a physical toe plate and open carrying frame");
    require(truck.inventory().model.massKg<15,"An empty hand truck must remain a light grabbable prop");
}
}

int main() {
    try {
        nativeContracts(); workshopSupports(); warehouseSupports(); handTruckFootprint();
        std::cout << "Industrial furniture primitive, open-gap and support checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
