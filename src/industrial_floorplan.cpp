#include "industrial_floorplan.hpp"
#include "building_use.hpp"
#include "house_basement.hpp"
#include "open_building_layout.hpp"
#include "utility_floorplan.hpp"
#include "utility_service_rooms.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
using namespace house_layout;
using Purpose=HouseRoom::Purpose;

Purpose mainPurpose(IndustrialUse use) {
    return use==IndustrialUse::Garage ? Purpose::Garage :
        use==IndustrialUse::Workshop ? Purpose::Workshop : Purpose::Warehouse;
}
void markIndustrial(HouseFloorplan& plan,IndustrialUse use) {
    plan.industrial=use;
    for (auto& room : plan.rooms) {
        room.kind=HouseRoom::Kind::OpenRoom;
        if (room.purpose==Purpose::Unspecified) room.purpose=mainPurpose(use);
        if (room.purpose==Purpose::Garage)
            room.label=plan.activity==BuildingActivity::GarageBlock ? "garage block" : "garage";
        else if (room.purpose==Purpose::Workshop) room.label="workshop";
        else if (room.purpose==Purpose::Warehouse) room.label="warehouse";
        else if (room.purpose==Purpose::UtilityStorage) room.label="storage room";
        else if (room.purpose==Purpose::StaffToilet) room.label="staff toilet";
    }
}
}

IndustrialUse industrialBuildingUse(const Model::BuildingUse& use) {
    if (!utilityBuilding(use)) return IndustrialUse::None;
    switch (identifyBuildingActivity(use).kind) {
        case BuildingActivity::Garage:
        case BuildingActivity::GarageBlock:return IndustrialUse::Garage;
        case BuildingActivity::Workshop:return IndustrialUse::Workshop;
        case BuildingActivity::Warehouse:return IndustrialUse::Warehouse;
        default:return IndustrialUse::None;
    }
}

std::optional<HouseFloorplan> generateIndustrialFloorplan(const Model& model,const HouseSource& source,
        const std::vector<DoorPanel>& entrances,const BuildingSections* sections,bool serviceRooms) {
    const auto use=industrialBuildingUse(buildingUse(model,source.name));
    if (use==IndustrialUse::None) return {};
    auto base=generateUtilityFloorplan(model,source,entrances,sections);
    if (!base) return {};
    markIndustrial(*base,use);
    // Facade leaves do not establish ownership, private garage bays, vehicle
    // dimensions or delivery access. Keep the source's complete open space.
    if (!serviceRooms || use==IndustrialUse::Garage || !base->courtyards.empty() ||
            (sections && sections->sections.size()!=1)) return base;
    const auto shell=building_shell::inspect(model,source,1);
    if (!shell || !shell->closed) return base;

    auto result=*base;
    result.rooms.clear(); result.doors.clear(); result.stairs.clear(); result.passages.clear(); result.volumes.clear();
    result.structure={}; result.basementFloor.reset();
    std::vector<Entrance> accesses;
    for (const auto id : source.doors) {
        const auto& door=entrances.at(id);
        if (isBasementEntrance(door,result.floor)) continue;
        const glm::vec2 normal(door.outward.x,door.outward.z);
        accesses.push_back({id,shell->local({door.center.x,door.center.z}),
            {glm::dot(normal,shell->u),glm::dot(normal,shell->v)},door.halfExtents.x*2});
    }
    auto layout=generateOpenBuildingLayout(result,*shell,accesses);
    if (!layout) return base;
    addHouseBasement(result,*layout,source,entrances,*shell);
    std::vector<Rectangle> windows;
    for (const auto& face : building_shell::faces(model,source.windows)) {
        const float low=std::min({face[0].y,face[1].y,face[2].y}), high=std::max({face[0].y,face[1].y,face[2].y});
        if (high<result.floor+.05f || low>result.ceilingHeight(0)-.02f) continue;
        Rectangle window{glm::vec2(std::numeric_limits<float>::max()),glm::vec2(std::numeric_limits<float>::lowest())};
        for (const auto p : face) {
            const auto q=shell->local({p.x,p.z}); window.low=glm::min(window.low,q); window.high=glm::max(window.high,q);
        }
        windows.push_back(window);
    }
    const auto fitted=fitUtilityServiceRooms(*layout,*shell,accesses,windows,result.floorHeight(0),mainPurpose(use));
    if (!fitted) return base;
    house_layout::buildGeometry(result,source,*fitted,shell->origin,shell->u,shell->v,{shell->low,shell->high},shell->outline);
    markIndustrial(result,use);
    if (result.doors.size()>industrialDoorCapacity) throw std::logic_error("Industrial door reservation was exceeded");
    result.structure.boundsMin=result.minimum; result.structure.boundsMax=result.maximum;
    return result;
}
}
