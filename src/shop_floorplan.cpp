#include "shop_floorplan.hpp"
#include "building_use.hpp"
#include "house_basement.hpp"
#include "utility_service_rooms.hpp"
#include "house_polygon.hpp"
#include "open_building_layout.hpp"
#include "utility_floorplan.hpp"

#include <algorithm>
#include <limits>
#include <optional>
#include <stdexcept>

namespace viewer {
namespace {
using namespace house_layout;
using Purpose = HouseRoom::Purpose;

void markShop(HouseFloorplan& plan,ShopUse use) {
    plan.shop=use;
    for (auto& room : plan.rooms) {
        room.kind=HouseRoom::Kind::OpenRoom;
        if (room.storey==0 && room.purpose==Purpose::Unspecified) room.purpose=Purpose::SalesFloor;
        if (room.purpose==Purpose::SalesFloor) room.label="sales floor";
        else if (room.purpose==Purpose::Stockroom) room.label="stockroom";
        else if (room.purpose==Purpose::StaffToilet) room.label="staff toilet";
    }
}
}

ShopUse smallShopUse(const Model::BuildingUse& use) {
    const auto policy=buildingUsePolicy(use);
    if (policy==BuildingUsePolicy::House || policy==BuildingUsePolicy::Apartments || policy==BuildingUsePolicy::Residential ||
        policy==BuildingUsePolicy::OpenShelter || identifyBuildingActivity(use).kind!=BuildingActivity::Retail) return ShopUse::None;
    const auto found=use.activityTags.find("shop");
    if (found==use.activityTags.end() || found->second.empty())
        return use.type=="retail" ? ShopUse::GeneralRetail : ShopUse::None;
    const auto& shop=found->second;
    if (shop=="convenience" || shop=="supermarket" || shop=="grocery" || shop=="superette") return ShopUse::Convenience;
    if (shop=="general" || shop=="variety_store" || shop=="newsagent" || shop=="kiosk") return ShopUse::GeneralRetail;
    return ShopUse::None;
}

std::optional<HouseFloorplan> generateShopFloorplan(const Model& model,const HouseSource& source,
        const std::vector<DoorPanel>& entrances,const BuildingSections* sections) {
    const auto use=smallShopUse(buildingUse(model,source.name));
    if (use==ShopUse::None) return {};
    auto base=generateUtilityFloorplan(model,source,entrances,sections);
    if (!base || base->upperFloors.size()>2) return {};
    float area=0;
    for (const auto& room : base->rooms) if (room.storey==0) area+=house_polygon::area(room.polygon);
    if (area<12 || area>600) return {};
    markShop(*base,use);
    if (!base->courtyards.empty() || (sections && sections->sections.size()!=1)) return base;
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
        for (const auto p : face) { const auto q=shell->local({p.x,p.z}); window.low=glm::min(window.low,q); window.high=glm::max(window.high,q); }
        windows.push_back(window);
    }
    const auto fitted=fitUtilityServiceRooms(*layout,*shell,accesses,windows,result.floorHeight(0),Purpose::SalesFloor);
    if (!fitted) return base;
    house_layout::buildGeometry(result,source,*fitted,shell->origin,shell->u,shell->v,{shell->low,shell->high},shell->outline);
    markShop(result,use);
    if (result.doors.size()>shopDoorCapacity) throw std::logic_error("Shop door reservation was exceeded");
    result.structure.boundsMin=result.minimum; result.structure.boundsMax=result.maximum;
    return result;
}
}
