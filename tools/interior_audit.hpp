#pragma once

#include "collision_world.hpp"
#include "door_layer.hpp"
#include "ground_items.hpp"
#include "house_floorplan.hpp"
#include "house_navigation.hpp"
#include "house_polygon.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

// Shared read-only publication-audit operations. These use the same source
// draws and supported navigation graph as runtime, without regenerating data.
namespace interior_audit {
inline std::string buildingName(const std::string& name,const std::string& suffix) {
    if (name.rfind("building_",0)!=0 || name.size()<=suffix.size() ||
        name.compare(name.size()-suffix.size(),suffix.size(),suffix)) return {};
    return name.substr(0,name.size()-suffix.size());
}

inline std::map<std::string,viewer::HouseSource> collectSources(
    const viewer::Model& model,const std::vector<viewer::DoorPanel>& panels) {
    std::map<std::string,viewer::HouseSource> sources;
    for (std::size_t index=0;index<model.draws.size();++index) {
        const auto& draw=model.draws[index];
        auto key=buildingName(draw.name,"_windows");
        if (!key.empty() && !draw.lowDetail) sources[key].windows.push_back(index);
        if (draw.detailDistance>0 && !draw.lowDetail) continue;
        key=buildingName(draw.name,"_walls");
        if (!key.empty()) sources[key].walls.push_back(index);
        key=buildingName(draw.name,"_roof");
        if (!key.empty()) sources[key].roofs.push_back(index);
    }
    for (std::size_t id=0;id<panels.size();++id) {
        const auto key=buildingName(model.draws.at(panels[id].draw).name,"_doors");
        const auto found=sources.find(key);
        if (found!=sources.end()) found->second.doors.push_back(id);
    }
    for (auto& [name,source]:sources) source.name=name;
    return sources;
}

inline float groundArea(const viewer::HouseFloorplan& plan) {
    float area=0;
    for (const auto& room:plan.rooms) if (room.storey==0) area+=viewer::house_polygon::area(room.polygon);
    return area;
}

inline bool connected(const viewer::HouseFloorplan& plan,const viewer::DoorLayer& doors,
                      const std::vector<std::size_t>& exteriorDoors) {
    const viewer::CollisionWorld support(plan.structure);
    const viewer::HouseNavigationGraph graph(plan,doors,support,0);
    return graph.reachesAllRooms(exteriorDoors);
}

// Feet positions and edge points are runtime Y-up metres. Check only introduced
// props, so closed door leaves and inherited map contacts cannot mask a new
// furnishing obstruction. The real standing capsule has a .30 m radius.
inline std::size_t checkWalkingRoutes(const viewer::HouseFloorplan& plan,
    const viewer::HouseNavigationGraph& graph,const viewer::CollisionWorld& props) {
    std::size_t checked=0;
    const auto check=[&](glm::vec3 point,const std::string& description) {
        const auto feet=point+glm::vec3(0,.003f,0);
        ++checked;
        if (!props.contacts(feet,.30f,1.8f,.005f).empty())
            throw std::runtime_error(plan.name+": contents block original navigation "+description+" at "+
                std::to_string(feet.x)+","+std::to_string(feet.y)+","+std::to_string(feet.z));
    };
    for (std::size_t index=0;index<graph.nodes().size();++index)
        check(graph.nodes()[index].point,"node "+std::to_string(index));
    for (std::size_t from=0;from<graph.edges().size();++from) for (const auto& edge:graph.edges()[from]) {
        if (edge.to<=from) continue;
        const auto description="edge "+std::to_string(from)+" -> "+std::to_string(edge.to);
        for (std::size_t segment=1;segment<edge.points.size();++segment) {
            const auto a=edge.points[segment-1],b=edge.points[segment];
            const int samples=std::max(1,int(std::ceil(glm::distance(a,b)/.08f)));
            for (int sample=0;sample<=samples;++sample)
                check(glm::mix(a,b,float(sample)/samples),description);
        }
    }
    return checked;
}

struct FurnishStats { std::size_t items=0,samples=0; };
using Populate=std::size_t (*)(const viewer::HouseFloorplan&,const viewer::DoorLayer&,
    const viewer::CollisionWorld&,viewer::PhysicsScene&,viewer::GroundItems&,std::uint32_t);

inline FurnishStats inspectFurniture(const viewer::HouseFloorplan& plan,viewer::DoorLayer& doors,
    viewer::CollisionWorld& collision,const std::shared_ptr<viewer::PhysicsWorld>& physics,
    const viewer::Model& model,Populate populate,std::size_t maximum,bool requireItems) {
    // Capture unobstructed graph routes before installing physical contents.
    const viewer::CollisionWorld support(plan.structure);
    const viewer::HouseNavigationGraph graph(plan,doors,support,0);
    viewer::GroundItems items(physics);
    struct RuntimeReset {
        viewer::CollisionWorld& collision;
        viewer::DoorLayer& doors;
        std::vector<std::size_t> installed;
        ~RuntimeReset() {
            collision.setItemBoxes(nullptr);
            collision.setRuntimeGeometry({});
            for (const auto id:installed) doors.evictRuntimeDoor(id);
        }
    } reset{collision,doors,{}};
    collision.setRuntimeGeometry(plan.structure);
    for (const auto& door:plan.doors) {
        reset.installed.push_back(door.id);
        doors.installRuntimeDoor(door.id,door.panel);
    }
    collision.setItemBoxes(&items.collisionBodies());
    viewer::PhysicsScene scene(physics,collision,model.boundsMin,model.boundsMax);
    FurnishStats result;
    result.items=populate(plan,doors,collision,scene,items,42);
    if ((requireItems && !result.items) || result.items>maximum || result.items!=items.count())
        throw std::runtime_error(plan.name+": furnishing failed its initial body budget");
    const viewer::Model empty;
    viewer::CollisionWorld props(empty);
    props.setItemBoxes(&items.collisionBodies());
    result.samples=checkWalkingRoutes(plan,graph,props);
    props.setItemBoxes(nullptr);
    return result;
}
}
