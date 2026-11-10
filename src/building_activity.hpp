#pragma once
#include "model.hpp"

namespace viewer {
// Activity refines an interior without replacing the original building category.
enum class BuildingActivity { Unknown, Industrial, Garage, GarageBlock, Workshop, Warehouse, Retail, Commercial, Office, VehicleWash, FuelStation, Service, Parking, ExcludedStructure };
struct BuildingActivityChoice {
    BuildingActivity kind=BuildingActivity::Unknown;
    std::string evidence; // Exact source key=value explaining the selection.
};
BuildingActivityChoice identifyBuildingActivity(const Model::BuildingUse& use);
const char* buildingActivityName(BuildingActivity activity);
// Names, operators and industrial land-use context never select a layout.
bool activityLayout(const Model::BuildingUse& use);
bool excludesBuildingInterior(const Model::BuildingUse& use);
}
