#include "industrial_fixture.hpp"
#include "section_fixture.hpp"
#include "industrial_floorplan.hpp"
#include "door_layer.hpp"
#include "physics_world.hpp"
#include "collision_world.hpp"
#include "house_navigation.hpp"
#include "house_polygon.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>

namespace {
using Purpose=viewer::HouseRoom::Purpose;
using Use=viewer::IndustrialUse;
void require(bool ok,const std::string& message) { if (!ok) throw std::runtime_error(message); }

void evidence() {
    for (const auto type : {"garage","garages"})
        require(viewer::industrialBuildingUse({type,""})==Use::Garage,
            "Both explicit garage forms must select an open garage profile");
    for (const auto& use : {viewer::Model::BuildingUse{"warehouse",""},
            {"industrial","",{{"industrial","warehouse"}}}, {"yes","",{{"building:usage","warehouse"}}}})
        require(viewer::industrialBuildingUse(use)==Use::Warehouse,"Direct warehouse evidence must select warehouse contents");
    for (const auto& use : {viewer::Model::BuildingUse{"yes","",{{"shop","car_repair"}}},
            {"commercial","",{{"craft","carpenter"}}}, {"yes","",{{"service","repair"}}}})
        require(viewer::industrialBuildingUse(use)==Use::Workshop,"Direct repair/craft evidence must select workshop contents");
    for (const auto type : {"house","apartments","residential","roof","carport"})
        require(viewer::industrialBuildingUse({type,"",{{"shop","car_repair"},{"industrial","warehouse"}}})==Use::None,
            "Residential and shelter priority must survive secondary industrial activities");
    for (const auto& use : {viewer::Model::BuildingUse{"industrial",""}, {"industrial","",{{"industrial","workshop"}}}, {"industrial","",{{"craft","carpenter"}}}, {"commercial",""}, {"yes",""},
            {"yes","",{{"name","Warehouse"},{"operator","Garage"},{"landuse","industrial"}}},
            {"retail","",{{"shop","tyres"}}}, {"yes","",{{"amenity","car_wash"}}},
            {"warehouse","",{{"man_made","storage_tank"}}}})
        require(viewer::industrialBuildingUse(use)==Use::None,
            "Generic industry, names, retail and excluded structures must not invent specialized operational use");
    require(viewer::industrialBuildingUse({"garage","",{{"shop","convenience"}}})==Use::Garage,
        "Explicit garage use must retain its existing source priority");
}

void physicalPaths(const viewer::HouseNavigationGraph& graph,const viewer::CollisionWorld& collision) {
    for (std::size_t from=0;from<graph.edges().size();++from) for (const auto& edge : graph.edges()[from]) {
        if (edge.to<=from) continue;
        for (std::size_t i=1;i<edge.points.size();++i) {
            const auto a=edge.points[i-1],b=edge.points[i];
            const int samples=std::max(1,int(std::ceil(glm::distance(a,b)/.08f)));
            for (int sample=0;sample<=samples;++sample) {
                const auto feet=glm::mix(a,b,float(sample)/samples)+glm::vec3(0,.07f,0);
                require(collision.contacts(feet,.30f,1.8f,.002f).empty(),
                    "Operational rooms must have physically clear standing-player routes");
            }
        }
    }
}

void generated(viewer::Model model,const std::string& name,Use expected,bool serviceRooms,
        bool complex=false,std::size_t storeys=1,bool basement=false) {
    std::cout<<"Industrial fixture "<<name<<" profile="<<int(expected)<<" floors="<<storeys<<" complex="<<complex<<'\n';
    auto panels=viewer::prepareDoorPanels(model);
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(panels,physics);
    auto source=industrial_fixture::source(model,panels,name);
    source.firstDoor=doors.reserveRuntimeDoors(viewer::industrialDoorCapacity);
    viewer::BuildingFootprints footprints(model);
    const auto sections=viewer::prepareBuildingSections(model,source,footprints,1);
    require(bool(sections)==complex,"Fixture must retain the expected actual-shell preparation path");
    const auto plan=viewer::generateIndustrialFloorplan(model,source,panels,sections ? &*sections : nullptr);
    require(plan && plan->industrial==expected,"Supported source evidence must retain its industrial profile");
    require(plan->osmBuildingType==model.buildingUses.at(name).type &&
        plan->activity==viewer::identifyBuildingActivity(model.buildingUses.at(name)).kind,
        "Specialization must preserve the original category and activity evidence");
    require(plan->upperFloors.size()+1==storeys && bool(plan->basementFloor)==basement,
        "Only evidenced storeys and prepared lower entrances may create levels");
    const auto main=expected==Use::Garage ? Purpose::Garage : expected==Use::Workshop ? Purpose::Workshop : Purpose::Warehouse;
    std::map<Purpose,std::size_t> roles;
    std::set<std::size_t> exterior;
    float area=0;
    for (const auto& room : plan->rooms) {
        require(viewer::house_polygon::simple(room.polygon) && !room.label.empty(),
            "Every operational room must retain a simple boundary and semantic label");
        if (room.storey==0) { area+=viewer::house_polygon::area(room.polygon); ++roles[room.purpose]; }
        else require(room.purpose==main,"Upper and basement operational space must retain its matching purpose");
        require(room.purpose==main || room.purpose==Purpose::UtilityStorage || room.purpose==Purpose::StaffToilet,
            "Industrial interiors must not acquire residential or retail room roles");
        if (!room.entrances.empty()) require(room.purpose==main,
            "Generated facade leaves must remain access to the main operational space");
        for (const auto id : room.entrances) require(exterior.insert(id).second,
            "Original exterior entrances must belong to exactly one retained room");
    }
    require(exterior==std::set<std::size_t>(source.doors.begin(),source.doors.end()),
        "Every original entrance must survive specialization");
    float footprintArea=viewer::house_polygon::area(plan->footprint);
    for (const auto& courtyard : plan->courtyards) footprintArea-=viewer::house_polygon::area(courtyard);
    require(std::abs(area-footprintArea)<.1f && roles[main]>0,
        "Ground rooms must tile the real operational footprint without overlaps or courtyard floors");
    if (serviceRooms) require(roles[Purpose::UtilityStorage]==1 && roles[Purpose::StaffToilet]==1 && plan->doors.size()==2,
        "A spacious simple workshop/warehouse must fit storage and a separately enclosed staff toilet");
    if (expected==Use::Garage) require(plan->doors.empty() && roles.size()==1,
        "Garages must remain open rather than infer private bays from generated facade doors");
    require(plan->doors.size()<=viewer::industrialDoorCapacity,"Generated doors must fit their cold reservation");
    for (std::size_t i=0;i<plan->doors.size();++i) {
        const auto& door=plan->doors[i];
        require(door.id==source.firstDoor+i && door.storey==0,
            "Staff doors need stable deterministic IDs on the ground storey");
        const auto right=door.panel.rotation*glm::vec3(1,0,0);
        for (const float side : {-1.f,1.f}) {
            const auto jamb=door.panel.center+right*(side*door.panel.halfExtents.x);
            require(plan->contains({jamb.x,jamb.z}),"The complete closed door leaf must fit inside the real shell");
        }
        doors.installRuntimeDoor(door.id,door.panel);
    }
    viewer::CollisionWorld collision(model,{},&doors); collision.setRuntimeGeometry(plan->structure);
    viewer::HouseNavigationGraph graph(*plan,doors,collision,0);
    require(graph.reachesAllRooms(source.doors),"Every retained operational room and storey needs a supported entrance route");
    for (std::size_t id=0;id<doors.count();++id) if (doors.present(id))
        doors.setAngle(id,doors.panel(id).inward ? -1.7f : 1.7f);
    physicalPaths(graph,collision);

    const auto again=viewer::generateIndustrialFloorplan(model,source,panels,sections ? &*sections : nullptr);
    require(again && again->rooms.size()==plan->rooms.size() && again->doors.size()==plan->doors.size(),
        "Industrial room and door topology must regenerate identically");
    for (std::size_t i=0;i<plan->rooms.size();++i)
        require(again->rooms[i].purpose==plan->rooms[i].purpose && again->rooms[i].polygon==plan->rooms[i].polygon,
            "Room purposes and boundaries must survive streaming deterministically");
    for (std::size_t i=0;i<plan->doors.size();++i)
        require(again->doors[i].id==plan->doors[i].id && again->doors[i].panel.center==plan->doors[i].panel.center,
            "Staff-door positions and reserved IDs must survive streaming deterministically");

    const auto open=viewer::generateIndustrialFloorplan(model,source,panels,sections ? &*sections : nullptr,false);
    require(open && open->industrial==expected && open->doors.empty() && open->upperFloors==plan->upperFloors &&
        open->basementFloor==plan->basementFloor && open->stairs.size()==plan->stairs.size(),
        "Safe open fallback must preserve the operational profile and original upper/basement access");
    for (const auto& room : open->rooms) require(room.purpose==main,
        "Rejecting optional service rooms must preserve operational furnishing roles on every storey");
    viewer::CollisionWorld openSupport(open->structure);
    viewer::HouseNavigationGraph openGraph(*open,doors,openSupport,0);
    require(openGraph.reachesAllRooms(source.doors),
        "The open operational fallback must retain supported routes from the real entrances");
}

void rejected() {
    for (const auto levels : {"0","nan","2;3","2.5","17"}) {
        auto model=industrial_fixture::building(14,18,glm::mat4(1),{"warehouse",levels});
        const auto doors=viewer::prepareDoorPanels(model); const auto input=industrial_fixture::source(model,doors);
        require(!viewer::generateIndustrialFloorplan(model,input,doors,nullptr),
            "Malformed or unsupported explicit levels must leave ordinary fallback to the caller");
    }
    auto model=industrial_fixture::building(); const auto doors=viewer::prepareDoorPanels(model);
    auto input=industrial_fixture::source(model,doors); input.doors.clear();
    require(!viewer::generateIndustrialFloorplan(model,input,doors,nullptr),"An enclosed operational building requires an actual entrance");
    input=industrial_fixture::source(model,doors); model.buildingUses[input.name]={"industrial","1"};
    require(!viewer::generateIndustrialFloorplan(model,input,doors,nullptr),"A generic industrial hall must retain neutral utility fallback");
}
}

int main() {
    try {
        evidence(); rejected();
        const auto moved=glm::translate(glm::mat4(1),{-1108,5,-250})*
            glm::rotate(glm::mat4(1),glm::radians(31.f),glm::vec3(0,1,0))*glm::scale(glm::mat4(1),{-1,1,1});
        for (const auto transform : {glm::mat4(1),moved}) {
            generated(industrial_fixture::building(3,5,transform,{"garage","1"}),"building_industrial",Use::Garage,false);
            generated(industrial_fixture::building(18,12,transform,{"garages","1"}),"building_industrial",Use::Garage,false);
            generated(industrial_fixture::building(14,18,transform),"building_industrial",Use::Workshop,true);
            generated(industrial_fixture::building(20,24,transform,{"warehouse","1"}),"building_industrial",Use::Warehouse,true);
            generated(industrial_fixture::building(4,5,transform,{"warehouse","1"}),"building_industrial",Use::Warehouse,false);
            generated(industrial_fixture::building(14,18,transform,{"yes","2",{{"shop","car_repair"}}},2),
                "building_industrial",Use::Workshop,false,false,2);
        }
        auto concave=house_fixture::outlined({{-6,-8},{-6,8},{6,8},{6,-5},{3,-5},{3,-8}},glm::mat4(1),1);
        concave.buildingUses["building_house"]={"warehouse","1"};
        generated(std::move(concave),"building_house",Use::Warehouse,false,true);
        auto courtyard=section_fixture::courtyard(1);
        courtyard.buildingUses["building_sections"]={"yes","1",{{"craft","welder"}}};
        generated(std::move(courtyard),"building_sections",Use::Workshop,false,true);
        auto basement=industrial_fixture::building(14,18,glm::mat4(1),{"warehouse","2"},2);
        interior_fixture::quad(basement,{-3,-2.6f,-9},{-2,-2.6f,-9},{-2,-.5f,-9},{-3,-.5f,-9},"building_industrial_doors");
        basement.draws.erase(std::remove_if(basement.draws.begin(),basement.draws.end(),[](const auto& draw) { return draw.name=="terrain"; }),basement.draws.end());
        generated(std::move(basement),"building_industrial",Use::Warehouse,false,false,2,true);
        std::cout<<"Industrial evidence, open garages, supported service rooms and deterministic navigation checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
