#include "house_navigation_space.hpp"
#include "house_floorplan.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>

namespace viewer {
std::vector<std::shared_ptr<const HouseNavigationSpace>> prepareHouseNavigationSpaces(const HouseFloorplan& plan) {
    std::vector<std::shared_ptr<const HouseNavigationSpace>> result(plan.rooms.size());
    if (plan.passages.empty()) return result;
    std::vector<std::size_t> parent(plan.rooms.size()); std::iota(parent.begin(),parent.end(),0);
    const auto root=[&](std::size_t node) { while (parent[node]!=node) node=parent[node]; return node; };
    std::vector<std::vector<const HousePassage*>> openings(plan.rooms.size());
    for (const auto& passage:plan.passages) {
        const auto a=passage.firstRoom,b=passage.secondRoom;
        if (a>=parent.size() || b>=parent.size() || plan.rooms[a].storey!=plan.rooms[b].storey) continue;
        if (std::abs(plan.roomFloor(plan.rooms[a])-plan.roomFloor(plan.rooms[b]))>.005f) continue;
        parent[root(b)]=root(a);
        openings[a].push_back(&passage); openings[b].push_back(&passage);
    }
    std::map<std::size_t,std::shared_ptr<HouseNavigationSpace>> spaces;
    for (std::size_t room=0;room<plan.rooms.size();++room) {
        if (openings[room].empty()) continue;
        auto& space=spaces[root(room)]; if (!space) space=std::make_shared<HouseNavigationSpace>();
        const auto& polygon=plan.rooms[room].polygon; space->regions.push_back(polygon);
        for (std::size_t edge=0;edge<polygon.size();++edge) {
            const auto a=polygon[edge],b=polygon[(edge+1)%polygon.size()],delta=b-a;
            const float length=glm::length(delta); if (length<.0001f) continue;
            const auto axis=delta/length; const glm::vec2 normal(-axis.y,axis.x);
            std::vector<std::pair<float,float>> cuts;
            for (const auto* passage:openings[room]) {
                const auto c=passage->a-a,d=passage->b-a;
                if (std::abs(glm::dot(c,normal))>.005f || std::abs(glm::dot(d,normal))>.005f) continue;
                const float low=std::max(0.f,std::min(glm::dot(c,axis),glm::dot(d,axis)));
                const float high=std::min(length,std::max(glm::dot(c,axis),glm::dot(d,axis)));
                if (high>low) cuts.emplace_back(low,high);
            }
            std::sort(cuts.begin(),cuts.end()); float previous=0;
            for (const auto& cut:cuts) {
                if (cut.first>previous+.0001f) space->walls.emplace_back(a+axis*previous,a+axis*cut.first);
                previous=std::max(previous,cut.second);
            }
            if (previous<length-.0001f) space->walls.emplace_back(a+axis*previous,b);
        }
        result[room]=space;
    }
    for (const auto& [representative,space]:spaces) {
        const float floor=plan.roomFloor(plan.rooms[representative]);
        for (const auto& stair:plan.stairs) {
            if (std::abs(stair.bottom.y-floor)<.08f) space->blocked.push_back(stair.ramp);
            if (std::abs(stair.top.y-floor)<.08f) space->blocked.push_back(stair.opening);
        }
        prepareHouseNavigationVisibility(space);
    }
    return result;
}
}
