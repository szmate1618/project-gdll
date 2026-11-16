#include "shop_fixture.hpp"
#include "section_fixture.hpp"
#include "shop_floorplan.hpp"
#include "utility_floorplan.hpp"
#include "building_use.hpp"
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
using ShopUse=viewer::ShopUse;
void require(bool ok,const std::string& message) { if (!ok) throw std::runtime_error(message); }

void evidence() {
    for (const auto type : {"convenience","supermarket","grocery","superette"})
        require(viewer::smallShopUse({"yes","",{{"shop",type}}})==ShopUse::Convenience,
            "Direct grocery/convenience evidence must select the convenience profile");
    for (const auto type : {"general","variety_store","newsagent","kiosk"})
        require(viewer::smallShopUse({"commercial","",{{"shop",type}}})==ShopUse::GeneralRetail,
            "Supported nonfood shop evidence must retain the generic retail profile");
    require(viewer::smallShopUse({"retail",""})==ShopUse::GeneralRetail,
        "A bare explicit retail building can use a general shop layout");
    for (const auto type : {"car","car_parts","car_repair","tyres","vacant","clothes","florist","no","unknown"})
        require(viewer::smallShopUse({"retail","",{{"shop",type}}})==ShopUse::None,
            "Unrelated, inactive or absent retail activity must not become a convenience store");
    for (const auto type : {"house","apartments","residential","garage","garages","industrial","warehouse","roof"})
        require(viewer::smallShopUse({type,"",{{"shop","convenience"}}})==ShopUse::None,
            "Explicit residential and utility priorities must survive shop tags");
    require(viewer::smallShopUse({"yes",""})==ShopUse::None && viewer::smallShopUse({"commercial",""})==ShopUse::None,
        "Names, shapes and generic commercial use alone are not shop evidence");
    require(viewer::smallShopUse({"retail","",{{"man_made","storage_tank"}}})==ShopUse::None,
        "Excluded structures must remain excluded");
}
viewer::HouseSource source(const viewer::Model& model,const std::vector<viewer::DoorPanel>& panels,const std::string& name) {
    viewer::HouseSource result; result.name=name;
    for (std::size_t i=0;i<model.draws.size();++i) {
        const auto& draw=model.draws[i];
        if (draw.name==name+"_walls" && draw.lowDetail) result.walls.push_back(i);
        if (draw.name==name+"_roof") result.roofs.push_back(i);
        if (draw.name==name+"_windows") result.windows.push_back(i);
    }
    for (std::size_t i=0;i<panels.size();++i) result.doors.push_back(i);
    return result;
}
void physicalPaths(const viewer::HouseNavigationGraph& graph,const viewer::CollisionWorld& collision) {
    for (std::size_t from=0;from<graph.edges().size();++from) for (const auto& edge : graph.edges()[from]) {
        if (edge.to<=from) continue;
        for (std::size_t i=1;i<edge.points.size();++i) {
            const auto a=edge.points[i-1], b=edge.points[i];
            const int samples=std::max(1,int(std::ceil(glm::distance(a,b)/.08f)));
            for (int sample=0;sample<=samples;++sample) {
                // Lift the test capsule above the support plane, including
                // the normal standing offset on the retained sloped ramps.
                const auto feet=glm::mix(a,b,float(sample)/samples)+glm::vec3(0,.07f,0);
                require(collision.contacts(feet,.30f,1.8f,.002f).empty(),
                    "Generated shop graph edges must provide physical standing-player clearance");
            }
        }
    }
}
void generated(viewer::Model model,const std::string& name,bool expectStaff,bool complex,std::size_t floors=1,bool basement=false) {
    std::cout<<"Shop fixture "<<name<<" complex="<<complex<<" floors="<<floors<<" basement="<<basement<<" y="<<model.boundsMin.y<<'\n';
    auto panels=viewer::prepareDoorPanels(model);
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(panels,physics);
    auto input=source(model,panels,name); input.firstDoor=doors.reserveRuntimeDoors(viewer::shopDoorCapacity);
    viewer::BuildingFootprints footprints(model);
    const auto sections=viewer::prepareBuildingSections(model,input,footprints,1);
    require(bool(sections)==complex,complex ? "Complex fixture must prepare its actual footprint" :
        "A plain orthogonal rectangle must retain the normal shell fast path");
    const auto plan=viewer::generateShopFloorplan(model,input,panels,sections ? &*sections : nullptr);
    require(plan.has_value(),"An eligible small shop must retain a supported shop layout");
    require(plan->shop==ShopUse::Convenience && plan->kind==viewer::HouseFloorplan::Kind::ActivityBuilding &&
        plan->osmBuildingType=="retail" && plan->activity==viewer::BuildingActivity::Retail,
        "Shop specialization must preserve original use and retain its explicit profile");
    require(plan->upperFloors.size()+1==floors && bool(plan->basementFloor)==basement,
        "Shop rooms must preserve evidenced storeys and prepared lower entrances");
    std::map<Purpose,std::size_t> roles;
    std::set<std::size_t> entrances;
    float area=0;
    for (const auto& room : plan->rooms) {
        require(viewer::house_polygon::simple(room.polygon),"Shop rooms must keep simple actual boundaries");
        if (room.storey!=0) {
            require(room.purpose==Purpose::Unspecified,"Upper and basement rooms must not become a second shop");
            continue;
        }
        area+=viewer::house_polygon::area(room.polygon); ++roles[room.purpose];
        require(room.purpose==Purpose::SalesFloor || room.purpose==Purpose::Stockroom || room.purpose==Purpose::StaffToilet,
            "Every specialized ground room needs an explicit shop purpose");
        require(!room.label.empty(),"Shop room purposes must have readable labels");
        if (room.purpose==Purpose::StaffToilet) require(room.entrances.empty(),"Exterior entries must never lead straight into the staff toilet");
    }
    for (const auto& room : plan->rooms) for (const auto id : room.entrances)
        require(entrances.insert(id).second,"Every original exterior door must belong to exactly one retained room");
    require(entrances==std::set<std::size_t>(input.doors.begin(),input.doors.end()),"Shop layout must preserve all original exterior entrances");
    float footprintArea=viewer::house_polygon::area(plan->footprint);
    for (const auto& courtyard : plan->courtyards) footprintArea-=viewer::house_polygon::area(courtyard);
    require(std::abs(area-footprintArea)<.1f && roles[Purpose::SalesFloor]>0,"Shop rooms must tile the actual ground footprint without overlaps");
    if (expectStaff) require(roles[Purpose::Stockroom]==1 && roles[Purpose::StaffToilet]==1 && plan->doors.size()==2,
        "A spacious uniform shop must fit a stockroom and staff toilet with separate doors");
    require(plan->doors.size()<=viewer::shopDoorCapacity,"Shop internal doors must fit their cold stable reservation");
    for (std::size_t i=0;i<plan->doors.size();++i) {
        const auto& door=plan->doors[i];
        require(door.id==input.firstDoor+i && door.storey==0,"Shop door IDs must be deterministic and stay on the ground floor");
        const auto right=door.panel.rotation*glm::vec3(1,0,0);
        for (const float side : {-1.f,1.f}) {
            const auto jamb=door.panel.center+right*(side*door.panel.halfExtents.x);
            require(plan->contains({jamb.x,jamb.z}),"The complete closed door leaf must fit within the actual facade boundary");
        }
        doors.installRuntimeDoor(door.id,door.panel);
    }
    viewer::CollisionWorld collision(model,{},&doors); collision.setRuntimeGeometry(plan->structure);
    viewer::HouseNavigationGraph graph(*plan,doors,collision,0);
    require(graph.reachesAllRooms(input.doors),"Every retained shop room and upper/basement level must be reachable from real entrances");
    for (std::size_t id=0;id<doors.count();++id) if (doors.present(id))
        doors.setAngle(id,doors.panel(id).inward ? -1.7f : 1.7f);
    physicalPaths(graph,collision);
    const auto repeated=viewer::generateShopFloorplan(model,input,panels,sections ? &*sections : nullptr);
    require(repeated && repeated->rooms.size()==plan->rooms.size() && repeated->doors.size()==plan->doors.size(),
        "Repeated shop generation must retain room and door topology");
    for (std::size_t i=0;i<plan->rooms.size();++i)
        require(plan->rooms[i].polygon==repeated->rooms[i].polygon && plan->rooms[i].purpose==repeated->rooms[i].purpose,
            "Shop rooms and their roles must regenerate identically");
    for (std::size_t i=0;i<plan->doors.size();++i)
        require(plan->doors[i].id==repeated->doors[i].id && plan->doors[i].panel.center==repeated->doors[i].panel.center,
            "Shop entrance positions and stable IDs must survive streaming");
}
void fallbacks() {
    auto model=shop_fixture::shop(4,4);
    auto panels=viewer::prepareDoorPanels(model); const auto input=source(model,panels,"building_shop");
    const auto tiny=viewer::generateShopFloorplan(model,input,panels,nullptr);
    require(tiny && tiny->rooms.size()==1 && tiny->doors.empty() && tiny->rooms.front().purpose==Purpose::SalesFloor,
        "A tiny shop must retain an open sales floor rather than force staff rooms");
    for (const auto size : {glm::vec2(2,4),glm::vec2(30,25)}) {
        auto outside=shop_fixture::shop(size.x,size.y); auto doors=viewer::prepareDoorPanels(outside);
        const auto building=source(outside,doors,"building_shop");
        require(!viewer::generateShopFloorplan(outside,building,doors,nullptr),"Oversized or undersized shops must retain ordinary utility fallback");
    }
    auto tall=shop_fixture::shop(12,16,glm::mat4(1),"convenience",4); auto doors=viewer::prepareDoorPanels(tall);
    const auto building=source(tall,doors,"building_shop");
    require(!viewer::generateShopFloorplan(tall,building,doors,nullptr),"Specialization must remain limited to small low-rise shops");
    for (const auto type : {"house","apartments","residential"}) {
        model.buildingUses["building_shop"].type=type;
        require(!viewer::generateShopFloorplan(model,input,panels,nullptr),"Mixed residential use must retain its residential layout priority");
    }
}
}

int main() {
    try {
        evidence(); fallbacks();
        const auto moved=glm::translate(glm::mat4(1),{-1108,5,-250})*
            glm::rotate(glm::mat4(1),glm::radians(31.f),glm::vec3(0,1,0))*glm::scale(glm::mat4(1),{-1,1,1});
        for (const auto transform : {glm::mat4(1),moved}) {
            generated(shop_fixture::shop(12,16,transform),"building_shop",true,false);
            generated(shop_fixture::shop(12,16,transform,"convenience",2),"building_shop",false,false,2);
        }
        auto concave=house_fixture::outlined({{-6,-8},{-6,8},{6,8},{6,-5},{3,-5},{3,-8}},glm::mat4(1),1);
        concave.buildingUses["building_house"]={"retail","1",{{"shop","convenience"}}};
        generated(std::move(concave),"building_house",false,true);
        auto skewed=house_fixture::outlined({{-6,-8},{-5.5f,8},{6,8},{5.5f,-8}},glm::mat4(1),1);
        skewed.buildingUses["building_house"]={"retail","1",{{"shop","convenience"}}};
        generated(std::move(skewed),"building_house",false,false);
        auto courtyard=section_fixture::courtyard(1);
        courtyard.buildingUses["building_sections"]={"retail","1",{{"shop","convenience"}}};
        generated(std::move(courtyard),"building_sections",false,true);
        auto basement=shop_fixture::shop(12,16,glm::mat4(1),"convenience",2);
        interior_fixture::quad(basement,{-3,-2.6f,-8},{-2,-2.6f,-8},{-2,-.5f,-8},{-3,-.5f,-8},"building_shop_doors");
        basement.draws.erase(std::remove_if(basement.draws.begin(),basement.draws.end(),[](const auto& draw) { return draw.name=="terrain"; }),basement.draws.end());
        generated(std::move(basement),"building_shop",false,false,2,true);
        std::cout<<"Small-shop evidence, service rooms, supported paths and deterministic fallback checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
