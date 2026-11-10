#include "utility_floorplan.hpp"
#include "building_use.hpp"
#include "building_storeys.hpp"
#include "house_basement.hpp"
#include "complex_floorplan.hpp"
#include "open_building_layout.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace viewer {
std::optional<HouseFloorplan> generateUtilityFloorplan(const Model& model,const HouseSource& source,
        const std::vector<DoorPanel>& entrances,const BuildingSections* sections) {
    const auto& use=buildingUse(model,source.name);
    if (!utilityBuilding(use) || source.doors.empty()) return {};
    const auto count=utilityStoreyCount(use);
    if (!count) return {};
    // Small individual garages need not satisfy the house/small-building area
    // or width thresholds. Actual access and navigation are checked by callers.
    const auto shell=sections ? std::optional<building_shell::Shell>{} : building_shell::inspect(model,source,1);
    if (!sections && (!shell || !shell->closed)) return {};
    float roof=sections ? std::numeric_limits<float>::lowest() : shell->eaves;
    if (sections) for (const auto& section:sections->sections) roof=std::max(roof,section.shell.eaves);
    float floor=std::numeric_limits<float>::lowest();
    for (const auto id:source.doors) floor=std::max(floor,entrances.at(id).center.y+entrances.at(id).halfExtents.y-2.1f);
    for (const auto id:source.walls) if (model.draws.at(id).buildingFloor) { floor=*model.draws.at(id).buildingFloor; break; }
    const float height=roof-.02f-floor;
    if (height<2.4f*float(*count) || height>50) return {};
    BuildingStoreys storeys{floor,roof-.02f,{}};
    const auto windows=building_shell::faces(model,source.windows);
    const auto heads=building_shell::windowHeads(windows);
    const bool align=heads.size()==*count && std::abs(heads.front()-floor-2.1f)<.15f;
    for (std::size_t level=1;level<*count;++level)
        storeys.upperFloors.push_back(align ? floor+heads[level]-heads.front() : floor+height*float(level)/float(*count));
    float previous=floor;
    for (const auto upper:storeys.upperFloors) {
        if (upper-previous<2.4f || storeys.ceiling-upper<2.4f) return {};
        for (const auto& face:windows)
            if (std::min({face[0].y,face[1].y,face[2].y})<upper-.02f &&
                    std::max({face[0].y,face[1].y,face[2].y})>upper+.02f) return {};
        previous=upper;
    }
    std::optional<HouseFloorplan> plan;
    if (sections) plan=generateComplexFloorplan(model,source,entrances,*sections,ComplexLayout::OpenSections,&storeys);
    else {
        HouseFloorplan result;
        result.name=source.name; result.floor=storeys.floor; result.ceiling=storeys.ceiling; result.upperFloors=storeys.upperFloors;
        std::vector<house_layout::Entrance> accesses;
        for (const auto id:source.doors) {
            const auto& door=entrances.at(id);
            if (isBasementEntrance(door,result.floor)) continue;
            const glm::vec2 normal(door.outward.x,door.outward.z);
            accesses.push_back({id,shell->local({door.center.x,door.center.z}),{glm::dot(normal,shell->u),glm::dot(normal,shell->v)},
                door.halfExtents.x*2});
        }
        auto layout=generateOpenBuildingLayout(result,*shell,accesses);
        if (!layout) return {};
        // A prepared lower doorway already exists in the map. Preserve its
        // supporting floor rather than discarding an entrance or treating the
        // opening as evidence for extra above-ground storeys.
        addHouseBasement(result,*layout,source,entrances,*shell);
        house_layout::buildGeometry(result,source,*layout,shell->origin,shell->u,shell->v,{shell->low,shell->high},shell->outline);
        result.minimum=glm::vec3(std::numeric_limits<float>::max()); result.maximum=-result.minimum;
        for (const auto point:result.footprint) {
            result.minimum=glm::min(result.minimum,{point.x,result.basementFloor.value_or(result.floor),point.y});
            result.maximum=glm::max(result.maximum,{point.x,result.ceiling,point.y});
        }
        result.structure.boundsMin=result.minimum; result.structure.boundsMax=result.maximum;
        plan=std::move(result);
    }
    if (!plan) return {};
    applyBuildingUse(*plan,use);
    const auto policy=buildingUsePolicy(use);
    plan->kind=policy==BuildingUsePolicy::Industrial ? HouseFloorplan::Kind::IndustrialBuilding :
        policy==BuildingUsePolicy::Garage ? HouseFloorplan::Kind::Garage :
        policy==BuildingUsePolicy::GarageBlock ? HouseFloorplan::Kind::GarageBlock : HouseFloorplan::Kind::ActivityBuilding;
    for (auto& room:plan->rooms) {
        room.kind=HouseRoom::Kind::OpenRoom;
        room.label=buildingActivityName(plan->activity);
        const auto shop=use.activityTags.find("shop");
        if (plan->activity==BuildingActivity::Retail && shop!=use.activityTags.end()) {
            if (shop->second=="car") room.label="vehicle showroom";
            else if (shop->second=="car_parts") room.label="parts shop";
            else if (shop->second=="tyres") room.label="tyre shop";
            else if (shop->second=="hardware" || shop->second=="doityourself") room.label="hardware shop";
            else room.label=shop->second=="vacant" ? "vacant shop" : shop->second;
        }
        if (plan->activity==BuildingActivity::Service) {
            for (const auto* key:{"amenity","healthcare"}) {
                const auto found=use.activityTags.find(key);
                if (found!=use.activityTags.end() && plan->activityEvidence==std::string(key)+"="+found->second) room.label=found->second;
            }
        }
        std::replace(room.label.begin(),room.label.end(),'_',' ');
    }
    return plan;
}
}
