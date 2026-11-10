#include "building_use.hpp"
#include <cmath>
#include <cstdlib>

namespace viewer {
const Model::BuildingUse& buildingUse(const Model& model,const std::string& name) {
    static const Model::BuildingUse absent;
    const auto found=model.buildingUses.find(name);
    return found==model.buildingUses.end() ? absent : found->second;
}
BuildingUsePolicy buildingUsePolicy(const Model::BuildingUse& use) {
    const auto& type=use.type;
    if (type.empty() || type=="yes") return BuildingUsePolicy::Unknown;
    if (type=="house" || type=="detached" || type=="semidetached_house" || type=="terrace" || type=="farm") return BuildingUsePolicy::House;
    if (type=="apartments" || type=="dormitory") return BuildingUsePolicy::Apartments;
    if (type=="residential") return BuildingUsePolicy::Residential;
    if (type=="industrial") return BuildingUsePolicy::Industrial;
    if (type=="garage") return BuildingUsePolicy::Garage;
    if (type=="garages") return BuildingUsePolicy::GarageBlock;
    if (type=="roof" || type=="carport") return BuildingUsePolicy::OpenShelter;
    return BuildingUsePolicy::Other;
}
bool permitsHouseLayout(const Model::BuildingUse& use) {
    const auto policy=buildingUsePolicy(use);
    return policy==BuildingUsePolicy::Unknown || policy==BuildingUsePolicy::House || policy==BuildingUsePolicy::Residential;
}
bool permitsApartmentLayout(const Model::BuildingUse& use) {
    const auto policy=buildingUsePolicy(use);
    return policy==BuildingUsePolicy::Unknown || policy==BuildingUsePolicy::Apartments || policy==BuildingUsePolicy::Residential;
}
bool utilityBuilding(const Model::BuildingUse& use) {
    const auto policy=buildingUsePolicy(use);
    return policy==BuildingUsePolicy::Industrial || policy==BuildingUsePolicy::Garage || policy==BuildingUsePolicy::GarageBlock;
}
std::optional<std::size_t> utilityStoreyCount(const Model::BuildingUse& use) {
    if (use.levels.empty()) return 1;
    char* end=nullptr;
    const float value=std::strtof(use.levels.c_str(),&end);
    if (end!=use.levels.c_str()+use.levels.size() || !std::isfinite(value) || value<1 || value>16 || std::floor(value)!=value) return {};
    return static_cast<std::size_t>(value);
}
}
