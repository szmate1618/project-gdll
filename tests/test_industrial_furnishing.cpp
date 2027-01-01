#include "industrial_fixture.hpp"
#include "section_fixture.hpp"
#include "industrial_furnishing.hpp"
#include "collision_box.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "floorplan_layer.hpp"
#include "furniture.hpp"
#include "ground_items.hpp"
#include "house_navigation.hpp"
#include "house_polygon.hpp"
#include "interior_objects.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>

namespace {
using Kind=viewer::FurnitureKind;
using Purpose=viewer::HouseRoom::Purpose;
using Profile=viewer::HouseFloorplan::IndustrialKind;
void require(bool value,const std::string& message) { if (!value) throw std::runtime_error(message); }
std::string prototype(Kind kind) { return viewer::furnitureItem(kind).prototype(); }
struct Fixture {
    viewer::Model source;
    std::shared_ptr<viewer::PhysicsWorld> physics;
    viewer::DoorLayer doors;
    viewer::BoxLayer boxes;
    viewer::GroundItems items;
    viewer::CollisionWorld collision;
    viewer::PhysicsScene scene;
    viewer::FloorplanLayer floorplans;
    viewer::InteriorObjects interiors;
    Fixture(float width=14,float depth=18,const glm::mat4& transform=glm::mat4(1),
            const viewer::Model::BuildingUse& use={"yes","1",{{"craft","carpenter"}}},int levels=1)
        : Fixture(industrial_fixture::building(width,depth,transform,use,levels),"building_industrial") {}
    Fixture(viewer::Model input,const std::string& name)
        : source(std::move(input)),physics(std::make_shared<viewer::PhysicsWorld>()),
          doors(viewer::prepareDoorPanels(source),physics),boxes(physics),items(physics),collision(source,{},&doors),
          scene(physics,collision,source.boundsMin,source.boundsMax),floorplans(source,doors,collision),interiors(source,doors,17) {
        collision.setBoxes(&boxes); collision.setItemBoxes(&items.collisionBodies());
        floorplans.pinBuildings({name}); floorplans.update({});
        require(floorplans.residentCount()==1,"An industrial fixture must generate a resident interior");
        require(plan().industrial!=Profile::None,"A direct industrial use must retain its operational profile");
    }
    const viewer::HouseFloorplan& plan() const { return floorplans.resident().begin()->second; }
    std::size_t populate(std::uint32_t seed=17) {
        return viewer::populateIndustrialFurniture(plan(),doors,collision,scene,items,seed);
    }
};
std::map<std::string,int> kinds(const Fixture& fixture) {
    std::map<std::string,int> result;
    for (const auto& pose : fixture.items.poses()) ++result[pose.entry.item.prototype()];
    return result;
}
void graphRoutes(Fixture& fixture,const viewer::HouseNavigationGraph& graph) {
    const viewer::Model empty; viewer::CollisionWorld props(empty);
    props.setItemBoxes(&fixture.items.collisionBodies());
    const auto clear=[&](glm::vec3 point) {
        require(props.contacts(point+glm::vec3(0,.003f,0),.30f,1.8f,.005f).empty(),
            "Industrial contents must preserve every exact standing AI node and supported route");
    };
    for (const auto& node : graph.nodes()) clear(node.point);
    for (std::size_t from=0;from<graph.edges().size();++from) for (const auto& edge : graph.edges()[from]) {
        if (edge.to<=from) continue;
        for (std::size_t segment=1;segment<edge.points.size();++segment) {
            const auto a=edge.points[segment-1],b=edge.points[segment];
            const int samples=std::max(1,int(std::ceil(glm::distance(a,b)/.08f)));
            for (int sample=0;sample<=samples;++sample) clear(glm::mix(a,b,float(sample)/samples));
        }
    }
    props.setItemBoxes(nullptr);
}
void placement(Fixture& fixture) {
    const viewer::HouseNavigationGraph graph(fixture.plan(),fixture.doors,fixture.collision,0);
    const auto count=fixture.populate();
    require(count==fixture.items.count() && count>0 && count<=96,"Industrial rooms need bounded independent physical objects");
    const auto found=kinds(fixture);
    if (fixture.plan().industrial==Profile::Garage || fixture.plan().industrial==Profile::Workshop) {
        require(found.count(prototype(Kind::Workbench)) && found.count(prototype(Kind::ToolCabinet)) &&
            found.count(prototype(Kind::Toolbox)) && found.count(prototype(Kind::PartsBin)),
            "Roomy garages and workshops need usable benches, tool storage and separate small contents");
    } else {
        require(found.count(prototype(Kind::PalletRack)) && found.count(prototype(Kind::WoodenPallet)) &&
            found.count(prototype(Kind::StockCarton)) && found.count(prototype(Kind::HandTruck)),
            "Roomy warehouses need native racks, separate pallets, movable stock and a hand truck");
    }
    for (const auto kind : {Kind::Bed,Kind::Sofa,Kind::Refrigerator,Kind::TeddyBear,Kind::ShopGondola,Kind::CashRegister})
        require(!found.count(prototype(kind)),"Operational rooms must not inherit household or retail furniture");
    viewer::CollisionWorld structure(fixture.source,{},&fixture.doors);
    structure.setRuntimeGeometry(fixture.plan().structure);
    std::set<viewer::ItemId> identities;
    for (const auto& pose : fixture.items.poses()) {
        require(identities.insert(pose.entry.item.id()).second,"Physical industrial objects need unique stable identities");
        require(structure.contacts({pose.body.center,pose.body.halfExtents,pose.body.rotation},.005f).empty(),
            "Industrial contents must clear source walls, generated floors and closed doors");
        const viewer::HouseRoom* owner=nullptr;
        for (const auto& room : fixture.plan().rooms) if (viewer::house_polygon::contains(room.polygon,{pose.body.center.x,pose.body.center.z}) &&
                pose.body.center.y>fixture.plan().roomFloor(room) && pose.body.center.y<fixture.plan().ceilingHeight(room.storey)) { owner=&room; break; }
        require(owner,"Every industrial body must occupy a supported operational room and storey");
        const bool sanitary=pose.entry.item.prototype()==prototype(Kind::Toilet) || pose.entry.item.prototype()==prototype(Kind::Washbasin);
        require(!sanitary || owner->purpose==Purpose::StaffToilet,"Sanitary fixtures belong inside an actual staff WC");
    }
    graphRoutes(fixture,graph);
}
void supportedContents(Fixture& fixture) {
    std::map<std::uint64_t,float> initial;
    for (const auto& pose : fixture.items.poses()) {
        const auto type=pose.entry.item.prototype();
        if (type==prototype(Kind::Toolbox) || type==prototype(Kind::PartsBin) || type==prototype(Kind::StockCarton) || type==prototype(Kind::ShippingCrate))
            initial.emplace(pose.entry.id,pose.body.center.y);
    }
    require(initial.size()>=4,"The physical support fixture must exercise separate supported contents");
    for (int frame=0;frame<120;++frame) { fixture.items.prepare(fixture.scene,&fixture.doors); fixture.physics->step(1.f/60); }
    for (const auto& pose : fixture.items.poses()) if (initial.count(pose.entry.id))
        require(std::abs(pose.body.center.y-initial.at(pose.entry.id))<.10f,"Tools and stock must settle on real native support boards");
}
void ordinary() {
    Fixture workshop; placement(workshop); supportedContents(workshop);
    Fixture garage(8,10,glm::mat4(1),{"garage","1"}); placement(garage);
    const viewer::Model empty; viewer::CollisionWorld props(empty); props.setItemBoxes(&garage.items.collisionBodies());
    for (float z=-3;z<=3;z+=.2f) for (const float x : {-.9f,0.f,.9f})
        require(props.contacts({x,garage.plan().floorHeight(0)+.003f,z},.30f,1.8f,.005f).empty(),
            "Garage furnishings must retain generous central vehicle and working space");
    props.setItemBoxes(nullptr);
    Fixture warehouse(20,24,glm::mat4(1),{"warehouse","1"}); placement(warehouse); supportedContents(warehouse);
    require(kinds(warehouse).count(prototype(Kind::ShippingCrate)),"Native pallet boards must support a broad separate shipping crate");
    const auto transform=glm::translate(glm::mat4(1),glm::vec3(43,5,-28))*
        glm::rotate(glm::mat4(1),glm::radians(31.f),glm::vec3(0,1,0))*glm::scale(glm::mat4(1),glm::vec3(-1,1,1));
    Fixture rotated(14,18,transform); placement(rotated);
}
void compactAndUpper() {
    Fixture compact(3.2f,6,glm::mat4(1),{"garage","1"});
    const viewer::HouseNavigationGraph graph(compact.plan(),compact.doors,compact.collision,0);
    require(compact.populate()<=96,"A small garage must safely omit furnishings that do not fit"); graphRoutes(compact,graph);
    Fixture upper(20,24,glm::mat4(1),{"warehouse","2"},2); placement(upper);
    std::set<std::size_t> occupied;
    for (const auto& pose : upper.items.poses()) occupied.insert(pose.body.center.y<upper.plan().upperFloors.front() ? 0 : 1);
    require(occupied.size()==2,"Explicit operational upper floors should receive safe useful furnishings");
    Fixture large(45,50,glm::mat4(1),{"warehouse","1"});
    require(large.populate()>0 && large.items.count()<=96,"A large warehouse must retain the shared whole-building body budget");
}
std::map<std::string,viewer::BoxPose> placements(const Fixture& fixture) {
    std::map<std::string,viewer::BoxPose> result;
    // Compare each prototype in spawn order. Separate worlds issue distinct instance IDs.
    for (const auto& pose : fixture.items.poses())
        result.emplace(pose.entry.item.prototype() + "_" + std::to_string(pose.entry.id), pose.body);
    return result;
}
void repeatable() {
    Fixture first,same,other;
    first.populate(17); same.populate(17); other.populate(43);
    const auto a=placements(first),b=placements(same),c=placements(other);
    require(a.size()==b.size(),"An industrial profile and seed must reproduce the native object count");
    bool differs=a.size()!=c.size();
    for (const auto& [id,pose] : a) {
        const auto equal=b.find(id); require(equal!=b.end() && equal->second.center==pose.center && equal->second.rotation==pose.rotation,
            "Industrial native identities and placements must be deterministic");
        const auto changed=c.find(id); differs|=changed==c.end() || changed->second.center!=pose.center || changed->second.rotation!=pose.rotation;
    }
    require(differs,"A different seed should vary useful industrial fixture positions");
    auto fallback=first.plan(); fallback.industrial=Profile::None;
    require(viewer::populateIndustrialFurniture(fallback,first.doors,first.collision,first.scene,first.items,17)==0,
        "An untyped industrial hall must not be guessed to contain workshop or warehouse inventory");
}
void connectedSections() {
    for (auto model : {section_fixture::lShape(1),section_fixture::courtyard(1)}) {
        model.buildingUses["building_sections"]={"warehouse","1"};
        Fixture fixture(std::move(model),"building_sections");
        require(fixture.plan().rooms.size()>1,"Complex operational fixtures must exercise shared connected sections");
        const viewer::HouseNavigationGraph graph(fixture.plan(),fixture.doors,fixture.collision,0);
        require(fixture.populate(42)>0 && fixture.items.count()<=96,"Irregular warehouses must keep bounded supported inventory");
        graphRoutes(fixture,graph);
    }
}
void localRoofHeadroom() {
    auto model=section_fixture::building({{0,0},{0,24},{8,24},{8,8},{24,8},{24,0}},{},
        {{{{0,0},{0,24},{8,24},{8,0}},3.5f},{{{8,0},{8,8},{24,8},{24,0}},2.5f}},{0,4});
    model.buildingUses["building_sections"]={"warehouse","1"};
    Fixture fixture(std::move(model),"building_sections");
    require(fixture.plan().volumes.size()>1,"The roof regression must exercise different local wing ceilings");
    const viewer::HouseNavigationGraph graph(fixture.plan(),fixture.doors,fixture.collision,0);
    require(fixture.populate()>0,"Mixed-height operational wings must still receive safe furnishings");
    bool furnishedLowWing=false,compactRack=false;
    for (const auto& pose : fixture.items.poses()) {
        for (const float x : {-1.f,0.f,1.f}) for (const float z : {-1.f,0.f,1.f}) {
            const auto top=pose.body.center+pose.body.rotation*glm::vec3(pose.body.halfExtents.x*x,pose.body.halfExtents.y,pose.body.halfExtents.z*z);
            require(fixture.plan().containsInterior(top+glm::vec3(0,.10f,0)),
                "Physical stock and native rack tops must retain headroom below each wing's actual roof");
        }
        if (pose.body.center.x>8.5f) {
            furnishedLowWing=true;
            compactRack|=pose.entry.item.prototype()==prototype(Kind::ShelvingUnit);
            require(pose.entry.item.prototype()!=prototype(Kind::PalletRack),
                "A 2.5 m wing must use shorter shelving instead of a 2.4 m pallet rack without safe headroom");
        }
    }
    require(furnishedLowWing && compactRack,"Low operational wings should retain useful shorter storage");
    graphRoutes(fixture,graph);
}
void lifecycle() {
    for (const auto& use : {viewer::Model::BuildingUse{"garage","1"},viewer::Model::BuildingUse{"yes","1",{{"craft","carpenter"}}},
            viewer::Model::BuildingUse{"warehouse","1"}}) {
        Fixture fixture(14,18,glm::mat4(1),use);
        const glm::vec3 observer(0,1.7f,0);
        const auto furnish=[&]() { return fixture.interiors.furnish(fixture.floorplans,fixture.collision,fixture.scene,fixture.boxes,fixture.items,512,{observer}); };
        require(furnish()>1 && fixture.boxes.count()==0,"Typed operational furnishing must take priority over generic boxes");
        const auto before=fixture.items.poses(); const auto moved=before.back();
        const auto movedCenter=moved.body.center+glm::vec3(.12f,0,.08f);
        fixture.items.collisionBodies().setPose(moved.body.index,movedCenter,moved.body.rotation);
        require(fixture.items.erase(before.front().entry.id),"Collected industrial props must be removable independently");
        const auto remaining=fixture.items.count();
        require(furnish()==0 && fixture.items.count()==remaining,"Repeated updates must preserve moved and collected industrial contents");
        fixture.floorplans.pinBuildings({});
        std::vector<glm::vec3> supports; fixture.items.appendPhysicsSupportPositions(supports);
        fixture.floorplans.update({{1000,1.7f,1000}},supports);
        require(fixture.floorplans.residentCount()==1,"Resting industrial inventory must retain its streamed supporting floors");
        fixture.floorplans.update({observer}); require(furnish()==0,"Reentry must not refill an operational interior");
        const auto returned=fixture.items.poses();
        const auto same=std::find_if(returned.begin(),returned.end(),[&](const auto& pose) { return pose.entry.id==moved.entry.id; });
        require(same!=returned.end() && same->body.center==movedCenter,"Industrial reentry must preserve the authoritative moved pose");
        for (const auto& pose : fixture.items.poses()) fixture.items.erase(pose.entry.id);
        fixture.floorplans.update({{1000,1.7f,1000}});
        require(fixture.floorplans.residentCount()==0,"An empty distant building must release its generated floors");
        fixture.doors.setAngle(0,.7f); fixture.floorplans.update({observer});
        require(fixture.floorplans.residentCount()==1 && furnish()==0 && fixture.items.count()==0 && fixture.boxes.count()==0,
            "Regenerating an emptied operational interior must preserve collection and suppress generic box refill");
        fixture.interiors.resetFurniture(); require(furnish()>0,"An explicit session reset must repopulate cleared operational contents");
    }
}
}
int main() {
    try {
        ordinary(); compactAndUpper(); repeatable(); connectedSections(); localRoofHeadroom(); lifecycle();
        std::cout << "Industrial placement, supported stock, walking routes, determinism and lifecycle passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
