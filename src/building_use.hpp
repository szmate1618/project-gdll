#pragma once
#include "model.hpp"

namespace viewer {
struct HouseFloorplan;
enum class BuildingUsePolicy { Unknown, House, Apartments, Residential, Industrial, Garage, GarageBlock, Other, OpenShelter };
const Model::BuildingUse& buildingUse(const Model& model, const std::string& name);
BuildingUsePolicy buildingUsePolicy(const Model::BuildingUse& use);
bool permitsHouseLayout(const Model::BuildingUse& use);
bool permitsApartmentLayout(const Model::BuildingUse& use);
bool utilityBuilding(const Model::BuildingUse& use);
void applyBuildingUse(HouseFloorplan& plan,const Model::BuildingUse& use);
// Missing levels defaults to one. Invalid or unsupported explicit values reject
// additional geometry rather than treating generated windows as source evidence.
std::optional<std::size_t> utilityStoreyCount(const Model::BuildingUse& use);
}
