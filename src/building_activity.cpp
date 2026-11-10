#include "building_activity.hpp"
#include "building_use.hpp"
#include <algorithm>
#include <initializer_list>

namespace viewer {
namespace {
bool oneOf(const std::string& value,std::initializer_list<const char*> choices) {
    return std::any_of(choices.begin(),choices.end(),[&](const auto* choice) { return value==choice; });
}
}
BuildingActivityChoice identifyBuildingActivity(const Model::BuildingUse& use) {
    const auto tag=[&](const char* key)->const std::string& {
        static const std::string absent;
        const auto found=use.activityTags.find(key);
        return found==use.activityTags.end() ? absent : found->second;
    };
    const auto choice=[&](BuildingActivity kind,const char* key) { return BuildingActivityChoice{kind,std::string(key)+"="+tag(key)}; };
    const auto present=[&](const char* key) { return !tag(key).empty() && !oneOf(tag(key),{"no","none","unknown"}); };
    const auto primary=[&](BuildingActivity kind) { return BuildingActivityChoice{kind,"building="+use.type}; };
    // A tank-shaped infrastructure feature must never become an occupied hall.
    if (oneOf(tag("man_made"),{"storage_tank","gasometer","silo","water_tower","chimney"}))
        return choice(BuildingActivity::ExcludedStructure,"man_made");
    if (oneOf(use.type,{"storage_tank","gasometer","silo","water_tower"})) return primary(BuildingActivity::ExcludedStructure);
    if (use.type=="garage") return primary(BuildingActivity::Garage);
    if (use.type=="garages") return primary(BuildingActivity::GarageBlock);
    if (use.type=="warehouse") return primary(BuildingActivity::Warehouse);
    if (use.type=="industrial") return tag("industrial")=="warehouse" ? choice(BuildingActivity::Warehouse,"industrial") : primary(BuildingActivity::Industrial);
    if (tag("industrial")=="warehouse") return choice(BuildingActivity::Warehouse,"industrial");
    if (tag("shop")=="car_repair") return choice(BuildingActivity::Workshop,"shop");
    if (oneOf(tag("service"),{"repair","inspection","inspection;repair","repair;inspection"}) &&
            (tag("shop").empty() || oneOf(tag("shop"),{"tyres","car","car_repair"}))) return choice(BuildingActivity::Workshop,"service");
    if (tag("amenity")=="car_wash") return choice(BuildingActivity::VehicleWash,"amenity");
    if (tag("amenity")=="fuel") return choice(BuildingActivity::FuelStation,"amenity");
    if (present("industrial")) return choice(BuildingActivity::Industrial,"industrial");
    for (const auto* key:{"building:use","building:usage"}) {
        if (tag(key)=="industrial") return choice(BuildingActivity::Industrial,key);
        if (tag(key)=="warehouse") return choice(BuildingActivity::Warehouse,key);
        if (tag(key)=="garage") return choice(BuildingActivity::Garage,key);
        if (tag(key)=="garages") return choice(BuildingActivity::GarageBlock,key);
    }
    if (oneOf(tag("craft"),{"carpenter","metal_construction","welder","stonemason","blacksmith","joiner","sculptor"}))
        return choice(BuildingActivity::Workshop,"craft");
    if (present("shop")) return choice(BuildingActivity::Retail,"shop");
    if (present("office")) return choice(BuildingActivity::Office,"office");
    if (tag("amenity")=="parking" && oneOf(tag("parking"),{"multi-storey","underground"})) return choice(BuildingActivity::Parking,"parking");
    if (oneOf(tag("man_made"),{"water_works","pumping_station","wastewater_plant"})) return choice(BuildingActivity::Service,"man_made");
    if (present("healthcare")) return choice(BuildingActivity::Service,"healthcare");
    if (oneOf(tag("amenity"),{"pharmacy","clinic","doctors","veterinary","school","kindergarten","post_office","police","bank","townhall",
            "courthouse","restaurant","pub","cafe","fast_food","bar","ice_cream","community_centre","arts_centre","theatre","library","place_of_worship","car_rental","toilets"}))
        return choice(BuildingActivity::Service,"amenity");
    if (present("craft")) return choice(BuildingActivity::Service,"craft");
    if (use.type=="retail") return primary(BuildingActivity::Retail);
    if (use.type=="commercial") return primary(BuildingActivity::Commercial);
    if (use.type=="office") return primary(BuildingActivity::Office);
    if (use.type=="service") return primary(BuildingActivity::Service);
    return {};
}
const char* buildingActivityName(BuildingActivity activity) {
    switch (activity) {
        case BuildingActivity::Industrial:return "industrial hall";
        case BuildingActivity::Garage:return "garage";
        case BuildingActivity::GarageBlock:return "garage block";
        case BuildingActivity::Workshop:return "workshop";
        case BuildingActivity::Warehouse:return "warehouse";
        case BuildingActivity::Retail:return "retail space";
        case BuildingActivity::Commercial:return "business space";
        case BuildingActivity::Office:return "office";
        case BuildingActivity::VehicleWash:return "vehicle wash";
        case BuildingActivity::FuelStation:return "fuel-station service area";
        case BuildingActivity::Service:return "service space";
        case BuildingActivity::Parking:return "parking space";
        case BuildingActivity::ExcludedStructure:return "non-occupiable structure";
        case BuildingActivity::Unknown:return "unknown";
    }
    return "unknown";
}
bool excludesBuildingInterior(const Model::BuildingUse& use) {
    return identifyBuildingActivity(use).kind==BuildingActivity::ExcludedStructure;
}
bool activityLayout(const Model::BuildingUse& use) {
    const auto policy=buildingUsePolicy(use);
    if (policy==BuildingUsePolicy::House || policy==BuildingUsePolicy::Apartments ||
            policy==BuildingUsePolicy::Residential || policy==BuildingUsePolicy::OpenShelter) return false;
    const auto activity=identifyBuildingActivity(use).kind;
    return activity!=BuildingActivity::Unknown && activity!=BuildingActivity::ExcludedStructure;
}
}
