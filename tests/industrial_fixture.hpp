#pragma once

#include "shop_fixture.hpp"

namespace industrial_fixture {
inline viewer::Model building(float width=14,float depth=18,const glm::mat4& transform=glm::mat4(1),
        const viewer::Model::BuildingUse& use={"yes","1",{{"craft","carpenter"}}},int levels=1) {
    auto model=shop_fixture::shop(width,depth,transform,"",levels);
    for (auto& draw : model.draws) if (draw.name.rfind("building_shop",0)==0)
        draw.name.replace(0,13,"building_industrial");
    model.buildingUses.clear(); model.buildingUses["building_industrial"]=use;
    return model;
}
inline viewer::HouseSource source(const viewer::Model& model,const std::vector<viewer::DoorPanel>& doors,
        const std::string& name="building_industrial") {
    viewer::HouseSource result; result.name=name; result.firstDoor=100;
    for (std::size_t i=0;i<model.draws.size();++i) {
        const auto& draw=model.draws[i];
        if (draw.name==name+"_walls" && draw.lowDetail) result.walls.push_back(i);
        if (draw.name==name+"_roof") result.roofs.push_back(i);
        if (draw.name==name+"_windows") result.windows.push_back(i);
    }
    for (std::size_t i=0;i<doors.size();++i) result.doors.push_back(i);
    return result;
}
}
