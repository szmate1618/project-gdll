#pragma once
#include "house_fixture.hpp"
#include "house_floorplan.hpp"

namespace shop_fixture {
inline viewer::Model shop(float width=12, float depth=16, const glm::mat4& transform=glm::mat4(1),
                          const std::string& type="convenience", int levels=1) {
    auto model=house_fixture::outlined({{-width*.5f,-depth*.5f},{-width*.5f,depth*.5f},
        {width*.5f,depth*.5f},{width*.5f,-depth*.5f}},transform,levels);
    model.draws.erase(std::remove_if(model.draws.begin(),model.draws.end(),[](const auto& draw) {
        return draw.name=="building_house_windows";
    }),model.draws.end());
    for (auto& draw:model.draws) if (draw.name.rfind("building_house",0)==0)
        draw.name.replace(0,14,"building_shop");
    for (const float sign:{-1.f,1.f}) {
        const float center=sign*width*.3f, z=depth*.5f;
        interior_fixture::quad(model,{center-.7f,.65f,z},{center+.7f,.65f,z},
            {center+.7f,2.1f,z},{center-.7f,2.1f,z},"building_shop_windows",transform);
    }
    model.buildingUses["building_shop"]={"retail",std::to_string(levels),{{"shop",type}}};
    interior_fixture::bounds(model); return model;
}
inline viewer::HouseSource source(const viewer::Model& model,const std::vector<viewer::DoorPanel>& doors) {
    viewer::HouseSource result; result.name="building_shop"; result.firstDoor=100;
    for (std::size_t i=0;i<model.draws.size();++i) {
        const auto& draw=model.draws[i];
        if (draw.name=="building_shop_walls" && draw.lowDetail) result.walls.push_back(i);
        if (draw.name=="building_shop_roof") result.roofs.push_back(i);
        if (draw.name=="building_shop_windows") result.windows.push_back(i);
    }
    for (std::size_t i=0;i<doors.size();++i) result.doors.push_back(i);
    return result;
}
}
