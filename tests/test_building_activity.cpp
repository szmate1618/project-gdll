#include "house_fixture.hpp"
#include "section_fixture.hpp"
#include "building_use.hpp"
#include "floorplan_layer.hpp"
#include "house_navigation.hpp"
#include "door_layer.hpp"
#include "collision_world.hpp"
#include "physics_world.hpp"
#include <iostream>
#include <stdexcept>

namespace {
using Activity=viewer::BuildingActivity;
using Use=viewer::Model::BuildingUse;
using Kind=viewer::HouseFloorplan::Kind;
void require(bool condition,const char* message) { if (!condition) throw std::runtime_error(message); }
void rules() {
    struct Case { Use use; Activity activity; bool routed; };
    const std::vector<Case> cases{
        {{"yes","",{{"shop","car_repair"}}},Activity::Workshop,true},
        {{"commercial","",{{"shop","tyres"}}},Activity::Retail,true},
        {{"commercial","",{{"shop","tyres"},{"service","inspection;repair"}}},Activity::Workshop,true},
        {{"yes","",{{"industrial","warehouse"}}},Activity::Warehouse,true},
        {{"warehouse","",{{"shop","hvac"}}},Activity::Warehouse,true},
        {{"yes","",{{"craft","carpenter"}}},Activity::Workshop,true},
        {{"yes","",{{"craft","photographer"}}},Activity::Service,true},
        {{"yes","",{{"amenity","car_wash"}}},Activity::VehicleWash,true},
        {{"retail","",{{"amenity","fuel"}}},Activity::FuelStation,true},
        {{"yes","",{{"shop","car"}}},Activity::Retail,true},
        {{"yes","",{{"shop","car_parts"}}},Activity::Retail,true},
        {{"yes","",{{"shop","hardware"}}},Activity::Retail,true},
        {{"yes","",{{"office","government"}}},Activity::Office,true},
        {{"yes","",{{"amenity","pharmacy"}}},Activity::Service,true},
        {{"yes","",{{"man_made","water_works"}}},Activity::Service,true},
        {{"yes","",{{"building:use","garage"}}},Activity::Garage,true},
        {{"yes","",{{"amenity","parking"},{"parking","multi-storey"}}},Activity::Parking,true},
        {{"garage","",{{"shop","car_parts"}}},Activity::Garage,true},
        {{"garages","",{{"shop","car_repair"}}},Activity::GarageBlock,true},
        {{"house","",{{"shop","car_repair"}}},Activity::Workshop,false},
        {{"apartments","",{{"shop","supermarket"}}},Activity::Retail,false},
        {{"roof","",{{"amenity","fuel"}}},Activity::FuelStation,false},
        {{"yes","",{{"name","Factory garage"},{"operator","Industrial Company"},{"landuse","industrial"}}},Activity::Unknown,false},
        {{"yes","",{{"disused:shop","car_repair"}}},Activity::Unknown,false},
        {{"yes","",{{"shop","no"},{"industrial","no"},{"craft","none"}}},Activity::Unknown,false},
        {{"yes","",{{"man_made","storage_tank"}}},Activity::ExcludedStructure,false},
        {{"industrial","",{{"man_made","gasometer"}}},Activity::ExcludedStructure,false}
    };
    for (const auto& test:cases) {
        const auto found=viewer::identifyBuildingActivity(test.use);
        require(found.kind==test.activity && viewer::utilityBuilding(test.use)==test.routed,
            "Activity selection must respect strong source tags, category priority and weak-evidence limits");
        if (found.kind!=Activity::Unknown) require(!found.evidence.empty(),"Every activity needs its exact source evidence");
    }
}
void streamed(viewer::Model model,const std::string& name,const Use& use,Activity activity,Kind kind,const std::string& label="") {
    model.buildingUses[name]=use;
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model),physics);
    viewer::CollisionWorld world(model,{},&doors);
    viewer::FloorplanLayer layer(model,doors,world);
    doors.setAngle(0,1.5f);layer.update({doors.panel(0).center});
    if (activity==Activity::ExcludedStructure) {
        require(layer.residentCount()==0,"Tanks/gasometers must receive neither rooms nor a basic interior slab"); return;
    }
    require(layer.residentCount()==1,"Source-refined buildings must retain a usable layout or fallback");
    const auto plan=layer.resident().begin()->second;
    require(plan.osmBuildingType==use.type && plan.activity==activity && !plan.activityEvidence.empty() && plan.kind==kind,
        "Original category, inferred activity and evidence must remain separate through generation");
    if (kind==Kind::ActivityBuilding) {
        require(plan.upperFloors.empty(),"Activities must not invent storeys");
        require(plan.industrial!=viewer::HouseFloorplan::IndustrialKind::None ? plan.doors.size()<=2 : plan.doors.empty(),
            "Only specialized industrial profiles may fit bounded service-room partitions");
        for (const auto& room:plan.rooms) {
            require(room.kind==viewer::HouseRoom::Kind::OpenRoom,"Activity rooms must remain open nonresidential space");
            if (!label.empty() && room.purpose!=viewer::HouseRoom::Purpose::UtilityStorage &&
                room.purpose!=viewer::HouseRoom::Purpose::StaffToilet)
                require(room.label==label,"Showrooms, parts shops and workshops need distinct activity labels");
        }
        std::vector<std::size_t> ids;for (std::size_t i=0;i<doors.count();++i) if (doors.present(i)) ids.push_back(i);
        const auto* graph=layer.navigationGraph(name);
        require(graph && graph->reachesAllRooms(ids),"Activity layouts must retain supported access to every room");
    }
    layer.update({});layer.update({doors.panel(0).center});
    const auto& again=layer.resident().begin()->second;
    require(plan.activity==again.activity && plan.activityEvidence==again.activityEvidence && plan.osmBuildingType==again.osmBuildingType,
        "Activity and original category must survive eviction/reentry");
    for (std::size_t i=0;i<plan.structure.primitives.size();++i) {
        const auto& a=plan.structure.primitives[i];const auto& b=again.structure.primitives[i];
        require(a.indices==b.indices && a.vertices.size()==b.vertices.size(),"Activity topology must regenerate exactly");
        for (std::size_t j=0;j<a.vertices.size();++j) require(a.vertices[j].position==b.vertices[j].position,"Activity coordinates must regenerate exactly");
    }
}
}
int main() {
    try {
        rules();
        streamed(house_fixture::house(),"building_house",{"yes","",{{"shop","car_repair"}}},Activity::Workshop,Kind::ActivityBuilding,"workshop");
        streamed(house_fixture::house(),"building_house",{"commercial","",{{"shop","car_repair"}}},Activity::Workshop,Kind::ActivityBuilding,"workshop");
        streamed(house_fixture::house(),"building_house",{"yes","",{{"shop","car"}}},Activity::Retail,Kind::ActivityBuilding,"vehicle showroom");
        streamed(house_fixture::house(),"building_house",{"yes","",{{"shop","car_parts"}}},Activity::Retail,Kind::ActivityBuilding,"parts shop");
        streamed(house_fixture::house(),"building_house",{"retail","",{{"shop","tyres"}}},Activity::Retail,Kind::ActivityBuilding,"tyre shop");
        streamed(house_fixture::house(),"building_house",{"yes","",{{"amenity","car_wash"}}},Activity::VehicleWash,Kind::ActivityBuilding,"vehicle wash");
        streamed(house_fixture::house(),"building_house",{"yes","",{{"man_made","water_works"}}},Activity::Service,Kind::ActivityBuilding);
        streamed(house_fixture::house(),"building_house",{"house","",{{"shop","car_repair"}}},Activity::Workshop,Kind::FamilyHouse);
        streamed(house_fixture::house(),"building_house",{"yes","50",{{"shop","car_repair"}}},Activity::Workshop,Kind::BasicBuilding);
        streamed(section_fixture::courtyard(2),"building_sections",{"warehouse",""},Activity::Warehouse,Kind::ActivityBuilding,"warehouse");
        for (const auto value:{"storage_tank","gasometer"})
            streamed(house_fixture::house(),"building_house",{"yes","",{{"man_made",value}}},Activity::ExcludedStructure,Kind::BasicBuilding);
        std::cout<<"Secondary OSM activity evidence, explicit category priority, special structures and streamed layouts passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
}
