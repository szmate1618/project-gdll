#include "house_fixture.hpp"
#include "section_fixture.hpp"
#include "apartment_fixture.hpp"
#include "building_use.hpp"
#include "door_layer.hpp"
#include "collision_world.hpp"
#include "floorplan_layer.hpp"
#include "house_navigation.hpp"
#include "physics_world.hpp"
#include "fps_controller.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using Kind=viewer::HouseFloorplan::Kind;
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
void check(viewer::Model model,const std::string& name,const std::string& type,Kind expected,
        const std::string& levels="",std::size_t storeys=1,bool basement=false) {
    model.buildingUses[name]={type,levels};
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model),physics);
    viewer::CollisionWorld world(model,{},&doors);
    viewer::FloorplanLayer floors(model,doors,world);
    // Keep the observer outside so interior membership cannot trigger loading.
    const auto outside = doors.panel(0).center + doors.panel(0).outward * .8f;
    floors.update({outside}); require(floors.residentCount()==0,"Typed buildings must retain open-door streaming");
    doors.setAngle(0,1.5f); floors.update({outside});
    require(floors.residentCount()==1,"Typed fixture must retain its interior or basic floor");
    require(!floors.navigationHouse(outside), "An open exterior door must not include the street in the building");
    const auto plan=floors.resident().begin()->second;
    if (plan.kind!=expected) std::cerr<<"Wrong layout for "<<type<<" levels="<<levels<<" got="<<int(plan.kind)<<" expected="<<int(expected)<<'\n';
    require(plan.kind==expected && plan.osmBuildingType==type,"Source use must take priority and survive all layout choices");
    if (expected==Kind::IndustrialBuilding || expected==Kind::Garage || expected==Kind::GarageBlock) {
        require(plan.doors.empty() && bool(plan.basementFloor)==basement,"Utility layouts need no internal doors and basements require prepared lower entrances");
        require(plan.upperFloors.size()+1==storeys,"Only original level tags may create utility upper floors");
        for (const auto& room:plan.rooms) require(room.kind==viewer::HouseRoom::Kind::OpenRoom,"Utility rooms must remain open and nonresidential");
        const auto* graph=floors.navigationGraph(name);
        std::vector<std::size_t> exterior;
        for (std::size_t id=0;id<doors.count();++id) if (doors.present(id)) exterior.push_back(id);
        require(graph && graph->reachesAllRooms(exterior),"Every retained utility room must have a supported entrance route");
        {
            const auto& door=doors.panel(0);
            viewer::FPSController player; auto start=door.center+door.outward*.8f; start.y=plan.floor+.03f; player.teleport(start);
            viewer::FPSInput input; input.forward=1; input.yawDegrees=glm::degrees(std::atan2(-door.outward.z,-door.outward.x));
            bool entered=false;
            for (int frame=0;frame<180;++frame) {
                player.update(1.f/60,input,world);
                if (glm::dot(player.feet()-door.center,-door.outward)>.7f) { entered=true; break; }
            }
            require(entered,"Standing players must actually enter garages and industrial halls through their doors");
        }
        for (const auto& stair:plan.stairs) {
            auto direction=stair.top-stair.bottom; direction.y=0; direction=glm::normalize(direction);
            viewer::FPSController player; player.teleport(stair.bottom-direction*.5f+glm::vec3(0,.03f,0));
            viewer::FPSInput input; input.forward=1; input.yawDegrees=glm::degrees(std::atan2(direction.z,direction.x));
            bool arrived=false;
            for (int frame=0;frame<360;++frame) {
                player.update(1.f/60,input,world);
                if (glm::dot(player.feet()-stair.top,direction)>.35f && player.feet().y>=stair.top.y-.1f) { arrived=true; break; }
            }
            require(arrived,"Explicit utility storeys must connect through walkable stairs");
        }
    }
    if (type=="roof") require(!plan.containsInterior({0,1,0}),"Roof-only structures must not become enclosed interiors");
    floors.update({}); require(floors.residentCount()==0,"Typed interiors must evict normally");
    floors.update({doors.panel(0).center});
    const auto& again=floors.resident().begin()->second;
    require(again.kind==plan.kind && again.osmBuildingType==type && again.rooms.size()==plan.rooms.size(),"Type and topology must survive reentry");
    for (std::size_t i=0;i<plan.structure.primitives.size();++i) {
        const auto& a=plan.structure.primitives[i]; const auto& b=again.structure.primitives[i];
        require(a.indices==b.indices && a.vertices.size()==b.vertices.size(),"Typed topology must be deterministic");
        for (std::size_t j=0;j<a.vertices.size();++j) require(a.vertices[j].position==b.vertices[j].position,"Typed vertices must survive reentry exactly");
    }
}
}
int main() {
    try {
        const auto moved=glm::translate(glm::mat4(1),{-1108,5,-250})*glm::rotate(glm::mat4(1),glm::radians(31.f),glm::vec3(0,1,0))*glm::scale(glm::mat4(1),{-1,1,1});
        for (const auto transform:{glm::mat4(1),moved}) {
            check(house_fixture::house(transform,true,3),"building_house","industrial",Kind::IndustrialBuilding);
            check(house_fixture::house(transform,true,3),"building_house","garage",Kind::Garage);
            check(house_fixture::house(transform,true,3),"building_house","garages",Kind::GarageBlock);
            check(house_fixture::house(transform,true,2),"building_house","industrial",Kind::IndustrialBuilding,"2",2);
            check(house_fixture::house(transform,true,2),"building_house","garage",Kind::Garage,"2",2);
            check(house_fixture::outlined({{-1.5f,-2.5f},{-1.5f,2.5f},{1.5f,2.5f},{1.5f,-2.5f}},transform,1),
                "building_house","garage",Kind::Garage);
            check(section_fixture::courtyard(2,transform),"building_sections","industrial",Kind::IndustrialBuilding);
            check(section_fixture::lShape(2,transform,true),"building_sections","industrial",Kind::IndustrialBuilding);
            check(section_fixture::angled(2,transform),"building_sections","garage",Kind::Garage);
        }
        for (const auto type:{"school","apartments","unknown_explicit_type","roof"})
            check(house_fixture::house(),"building_house",type,Kind::BasicBuilding);
        for (const auto type:{"commercial","retail","warehouse","service","office"})
            check(house_fixture::house(),"building_house",type,Kind::ActivityBuilding);
        for (const auto type:{"yes","house","residential","farm"})
            check(house_fixture::house(),"building_house",type,Kind::FamilyHouse,"",2);
        check(apartment_fixture::block(24,20,5),"building_prefab","apartments",Kind::PrefabApartmentBlock,"",5);
        check(apartment_fixture::block(24,20,5),"building_prefab","house",Kind::BasicBuilding);
        check(apartment_fixture::block(24,20,5),"building_prefab","industrial",Kind::IndustrialBuilding);
        check(house_fixture::house(),"building_house","garage",Kind::BasicBuilding,"50");
        check(house_fixture::house(),"building_house","industrial",Kind::BasicBuilding,"3");
        for (const auto type:{"industrial","garage","garages"}) {
            auto model=house_fixture::house(glm::mat4(1),false);
            interior_fixture::quad(model,{-.5f,-2.6f,-6},{.5f,-2.6f,-6},{.5f,-.5f,-6},{-.5f,-.5f,-6},"building_house_doors");
            model.draws.erase(std::remove_if(model.draws.begin(),model.draws.end(),[](const auto& draw) { return draw.name=="terrain"; }),model.draws.end());
            check(std::move(model),"building_house",type,std::string(type)=="industrial" ? Kind::IndustrialBuilding :
                std::string(type)=="garage" ? Kind::Garage : Kind::GarageBlock,"",1,true);
        }
        {
            auto model=section_fixture::lShape(2);
            interior_fixture::quad(model,{0,-2.6f,3.5f},{0,-2.6f,4.5f},{0,-.5f,4.5f},{0,-.5f,3.5f},"building_sections_doors");
            model.draws.erase(std::remove_if(model.draws.begin(),model.draws.end(),[](const auto& draw) { return draw.name=="terrain"; }),model.draws.end());
            check(std::move(model),"building_sections","industrial",Kind::IndustrialBuilding,"",1,true);
        }
        for (const auto levels:{"nan","0","-1","2;3","2.5","17","garbage"})
            require(!viewer::utilityStoreyCount({"garage",levels}),"Malformed/unsupported levels must not create floors");
        std::cout<<"Explicit OSM priority, open utility halls, small garages, source levels and deterministic streaming passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
