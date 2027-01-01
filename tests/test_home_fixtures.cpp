#include "home_fixtures.hpp"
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
        const auto local = glm::inverse(part.rotation)*(point-part.center);
        if (glm::all(glm::lessThanEqual(glm::abs(local),part.size*.5f))) return true;
    }
    return false;
}
glm::vec3 dimensions(const viewer::Item& item) {
    const auto bounds = viewer::itemModelBounds(item.inventory().model);
    return bounds.maximum-bounds.minimum;
}

void nativeBoxModels() {
    using namespace viewer::home_fixtures;
    const std::array<viewer::Item,5> items{{kitchenSink(),washbasin(),bedsideCabinet(),radiator(),wallClock()}};
    std::set<std::string> ids;
    for (const auto& item : items) {
        require(ids.insert(item.prototype()).second && !item.custom() && item.hasTag("furniture") &&
                !item.hasTag("wall_mounted"),
            "Fixture definitions must be native physical props without an implicit mount");
        const auto& config = item.inventory().model;
        require(!config.parts.empty() && config.parts.size()<=64 && config.mesh.empty(),
            "Home fixtures must use bounded primitive compounds");
        for (const auto& part : config.parts)
            require(part.shape==viewer::ItemModelShape::Box && part.massKg && *part.massKg>0,
                "Every fixture surface must be a weighted physical box");
        double mass = 0;
        for (const auto value : viewer::itemPartMasses(config)) mass += value;
        require(std::abs(mass-config.massKg)<.001,"Fixture component masses must equal the physical total");
        (void)item.withModel(config);
        const auto model = viewer::buildItemModel(config);
        require(std::abs(model.boundsMin.y)<1e-5f && model.images.empty() && model.textures.empty(),
            "Fixture models must start at Y=0 with no image resources");
    }
}

void basinsAndSupports() {
    using namespace viewer::home_fixtures;
    const auto sink = kitchenSink();
    require(!solid(sink,{-.22f,.85f,0}) && !solid(sink,{-.22f,.76f,0}) &&
            solid(sink,{-.22f,.695f,0}) && solid(sink,{-.48f,.90f,0}),
        "A kitchen sink must have an open basin above a solid bottom and raised rim");
    require(solid(sink,{.35f,.87f,0}) && !solid(sink,{-.22f,1.03f,-.08f}),
        "A sink needs a usable worktop and empty space under the tap");
    const auto sinkSize = dimensions(sink);
    require(sinkSize.x>1.1f && sinkSize.x<1.4f && sinkSize.y>1.05f && sinkSize.y<1.3f,
        "Kitchen sink cabinet and tap must retain ordinary domestic scale");

    const auto basin = washbasin();
    require(!solid(basin,{0,.80f,0}) && !solid(basin,{0,.74f,0}) &&
            solid(basin,{0,.69f,0}) && solid(basin,{.26f,.85f,0}) && solid(basin,{0,.40f,-.05f}),
        "A pedestal washbasin must keep its bowl open and supported by its pedestal");
    const auto basinSize = dimensions(basin);
    require(basinSize.x>.50f && basinSize.x<.65f && basinSize.y>1.0f && basinSize.y<1.2f,
        "Washbasin and tap must have adult bathroom dimensions");

    const auto cabinet = bedsideCabinet();
    const auto& parts = cabinet.inventory().model.parts;
    const auto top = std::find_if(parts.begin(),parts.end(),[](const auto& part) { return part.name=="top"; });
    require(top!=parts.end() && std::abs(top->center.y+top->size.y*.5f-.58f)<1e-5f &&
            solid(cabinet,{0,.575f,0}) && !solid(cabinet,{0,.62f,0}),
        "The bedside cabinet needs a named flat top clear for loose belongings");
    const auto cabinetSize = dimensions(cabinet);
    require(cabinetSize.x>.45f && cabinetSize.x<.60f && cabinetSize.y>.5f && cabinetSize.y<.65f,
        "The bedside cabinet must fit beside a normal mattress");
}

void mountedDecorGeometry() {
    const auto radiator = viewer::home_fixtures::radiator();
    require(solid(radiator,{0,.32f,0}) && !solid(radiator,{.045f,.32f,0}) &&
            solid(radiator,{0,.08f,-.025f}),
        "Radiator fins need real gaps with separate connecting manifolds");
    int fins = 0, brackets = 0;
    for (const auto& part : radiator.inventory().model.parts) {
        fins += part.name.rfind("fin_",0)==0;
        brackets += part.name.find("wall_bracket")!=std::string::npos;
    }
    require(fins==9 && brackets==2 && dimensions(radiator).z<.20f,
        "The radiator needs distinct thin fins and rear wall brackets");

    const auto clock = viewer::home_fixtures::wallClock();
    int markers = 0, hands = 0;
    for (const auto& part : clock.inventory().model.parts) {
        markers += part.name.rfind("hour_marker_",0)==0;
        hands += part.name=="hour_hand" || part.name=="minute_hand";
    }
    require(markers==12 && hands==2 && solid(clock,{0,.17f,0}) &&
            solid(clock,{-.16f,.17f,0}) && dimensions(clock).z<.07f,
        "The wall clock must use a physical face, frame, twelve markers and two hands");
}
}

int main() {
    try {
        nativeBoxModels(); basinsAndSupports(); mountedDecorGeometry();
        std::cout << "Home fixture geometry checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
