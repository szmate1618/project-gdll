#pragma once
#include "house_fixture.hpp"

namespace window_fixture {
// Match generated GLBs, including actual holes and one indexed draw per material.
inline viewer::Model house(bool paired=true,const glm::mat4& transform=glm::mat4(1)) {
    auto input=house_fixture::house(transform);
    auto& draws=input.draws;
    draws.erase(std::remove_if(draws.begin(),draws.end(),[&](const auto& d) {
        const auto& p=input.primitives[d.primitive].vertices.front().position;
        return d.name=="building_house_detailed_walls" && std::abs(p.x)==.5f && p.x*p.z>0 && p.y<0;
    }),draws.end());
    for (float sign:{-1.f,1.f}) {
        const auto wall=[&](float x,float a,float y,float b) {
            interior_fixture::quad(input,{sign*x,y,sign*6},{sign*a,y,sign*6},
                {sign*a,b,sign*6},{sign*x,b,sign*6},"building_house_detailed_walls",transform);
        };
        wall(.5f,2,-.08f,6.5f); wall(3.2f,5,-.08f,6.5f);
        wall(2,3.2f,-.08f,.9f); wall(2,3.2f,2.1f,3.9f); wall(2,3.2f,5.1f,6.5f);
    }
    viewer::Model result;
    result.materials=input.materials;
    result.materials.push_back(result.materials.front());
    result.materials.back().alphaMode="BLEND";
    const std::string name=paired?"building_house":"building_house1";
    for (auto draw:draws) {
        const auto& src=input.primitives[draw.primitive];
        if (draw.name.rfind("building_house",0)==0) draw.name=name+draw.name.substr(14);
        if (draw.detailDistance) draw.detailGroup=name;
        const auto it=std::find_if(result.draws.begin(),result.draws.end(),[&](const auto& d){return d.name==draw.name;});
        if (it==result.draws.end()) {
            draw.primitive=result.primitives.size();
            result.draws.push_back(draw);
            result.primitives.push_back(src);
            if (draw.name==name+"_windows") result.primitives.back().material=1;
        } else {
            auto& dst=result.primitives[it->primitive];
            for (auto i:src.indices) dst.indices.push_back(i+dst.vertices.size());
            dst.vertices.insert(dst.vertices.end(),src.vertices.begin(),src.vertices.end());
        }
    }
    interior_fixture::bounds(result);
    return result;
}
} // namespace window_fixture
