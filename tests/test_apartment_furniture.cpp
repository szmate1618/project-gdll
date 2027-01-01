#include "apartment_fixture.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "floorplan_layer.hpp"
#include "fps_controller.hpp"
#include "furniture.hpp"
#include "ground_items.hpp"
#include "house_polygon.hpp"
#include "interior_furniture.hpp"
#include "interior_objects.hpp"
#include "physics_scene.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <set>
#include <stdexcept>
#include <iostream>

namespace {
void require(bool value,const std::string& message) { if (!value) throw std::runtime_error(message); }

struct Fixture {
    viewer::Model model;
    std::shared_ptr<viewer::PhysicsWorld> physics;
    viewer::DoorLayer doors;
    viewer::BoxLayer boxes;
    viewer::GroundItems items;
    viewer::CollisionWorld collision;
    viewer::PhysicsScene scene;
    viewer::FloorplanLayer floorplans;
    viewer::InteriorObjects interiors;
    Fixture(int storeys,float width=24,float depth=20)
        : model(apartment_fixture::block(width,depth,storeys)), physics(std::make_shared<viewer::PhysicsWorld>()),
          doors(viewer::prepareDoorPanels(model),physics), boxes(physics), items(physics), collision(model,{},&doors),
          scene(physics,collision,model.boundsMin,model.boundsMax), floorplans(model,doors,collision), interiors(model,doors,17) {
        collision.setBoxes(&boxes); collision.setItemBoxes(&items.collisionBodies());
        floorplans.pinBuildings({"building_prefab"}); floorplans.update({});
        require(floorplans.residentCount()==1,"Apartment fixture must produce a resident block");
        require(plan().kind==viewer::HouseFloorplan::Kind::PrefabApartmentBlock && !plan().apartments.empty(),
            "Apartment fixture must publish independently addressable units");
    }
    const viewer::HouseFloorplan& plan() const { return floorplans.resident().begin()->second; }
    std::size_t furnish(const std::vector<glm::vec3>& observers={}) {
        return interiors.furnish(floorplans,collision,scene,boxes,items,0,observers);
    }
    void clearItems() { for (const auto& pose : items.poses()) items.erase(pose.entry.id); }
};

glm::vec2 interiorPoint(const std::vector<glm::vec2>& polygon) {
    const auto triangles=viewer::house_polygon::triangles(polygon);
    require(triangles.size()>=3,"A unit room must have a triangulable interior");
    return (polygon[triangles[0]]+polygon[triangles[1]]+polygon[triangles[2]])/3.f;
}
glm::vec3 observerInside(const viewer::HouseFloorplan& plan,const viewer::HouseApartment& unit) {
    for (const auto room : unit.rooms) if (plan.rooms[room].purpose==viewer::HouseRoom::Purpose::Living) {
        const auto point=interiorPoint(plan.rooms[room].polygon);
        return {point.x,plan.roomFloor(plan.rooms[room])+1.3f,point.y};
    }
    const auto point=interiorPoint(unit.polygon);
    return {point.x,plan.floorHeight(unit.storey)+1.3f,point.y};
}
bool owns(const viewer::HouseFloorplan& plan,const viewer::HouseApartment& unit,const viewer::GroundItemPose& pose) {
    return pose.body.center.y>=plan.floorHeight(unit.storey)-.1f && pose.body.center.y<plan.ceilingHeight(unit.storey) &&
        viewer::house_polygon::contains(unit.polygon,{pose.body.center.x,pose.body.center.z});
}
std::size_t unitCount(const Fixture& fixture,const viewer::HouseApartment& unit) {
    std::size_t count=0;
    for (const auto& pose : fixture.items.poses()) count+=owns(fixture.plan(),unit,pose);
    return count;
}
void checkOwnership(const Fixture& fixture) {
    for (const auto& pose : fixture.items.poses()) {
        std::size_t owners=0;
        for (const auto& unit : fixture.plan().apartments) owners+=owns(fixture.plan(),unit,pose);
        require(owners==1,"Demand furnishings must stay within one flat and leave shared circulation empty");
    }
    for (const auto& unit : fixture.plan().apartments)
        require(unitCount(fixture,unit)<=60,"The furnishing budget belongs to each flat, not the entire block");
}

void demandAndPersistence(int storeys) {
    Fixture fixture(storeys);
    const auto& units=fixture.plan().apartments;
    const auto top=std::find_if(units.begin(),units.end(),[&](const auto& unit) { return unit.storey==std::size_t(storeys-1); });
    const auto ground=std::find_if(units.begin(),units.end(),[](const auto& unit) { return unit.storey==0; });
    require(top!=units.end() && ground!=units.end(),"Every block storey must expose unit metadata");
    fixture.doors.setAngle(top->entryDoor,.7f);
    require(fixture.furnish()==0 && fixture.furnish({{1000,1.7f,1000}})==0 && fixture.items.count()==0,
        "An old open flat door cannot populate a block without a nearby observer");
    const auto revision=fixture.floorplans.revision();
    require(fixture.furnish({observerInside(fixture.plan(),*ground)})>0,"Entering a ground-floor flat must activate its furnishings");
    require(unitCount(fixture,*top)==0,"An observer below a flat must not activate it through several floors");
    const auto topObserver=observerInside(fixture.plan(),*top);
    require(fixture.furnish({topObserver})>0 && unitCount(fixture,*top)>0,
        "Moving to an upper flat must activate it without changing floorplan residency");
    fixture.doors.setAngle(top->entryDoor,0);
    require(fixture.floorplans.revision()==revision,"Unit activation must not require rebuilding the floorplan");
    require(fixture.furnish({topObserver})==0,"A furnished flat must not duplicate contents on later updates");
    for (const auto& unit : units) {
        if (fixture.items.count()>60) break;
        fixture.furnish({observerInside(fixture.plan(),unit)});
    }
    require(fixture.items.count()>60,"Lower flats must not exhaust a whole-building budget and starve later units");
    checkOwnership(fixture);

    const auto topId=top->id;
    fixture.clearItems();
    require(fixture.furnish({topObserver})==0,"Collected or removed flat belongings must not respawn");
    fixture.floorplans.pinBuildings({}); fixture.floorplans.update({});
    require(fixture.floorplans.residentCount()==0,"An empty block must release its streamed floorplan");
    fixture.floorplans.pinBuildings({"building_prefab"}); fixture.floorplans.update({});
    const auto restored=std::find_if(fixture.plan().apartments.begin(),fixture.plan().apartments.end(),[&](const auto& unit) { return unit.id==topId; });
    require(restored!=fixture.plan().apartments.end() && fixture.furnish({observerInside(fixture.plan(),*restored)})==0,
        "Stable flat identities must preserve collected state through floorplan reloads");
    fixture.interiors.resetFurniture();
    require(fixture.furnish({observerInside(fixture.plan(),*restored)})>0,"A mission reset must permit fresh contents in the observed flat");
}

void activationOrder() {
    Fixture first(8), second(8);
    const auto& low=first.plan().apartments.front();
    const auto& high=first.plan().apartments.back();
    const auto a=observerInside(first.plan(),low), b=observerInside(first.plan(),high);
    first.furnish({a}); first.furnish({b});
    second.furnish({b}); second.furnish({a});
    const auto expected=first.items.poses();
    auto actual=second.items.poses();
    require(expected.size()==actual.size() && !expected.empty(),"Opposite activation orders must furnish the same two flats");
    std::set<viewer::ItemId> firstIds, secondIds;
    for (const auto& pose : expected) {
        const auto found=std::find_if(actual.begin(),actual.end(),[&](const auto& candidate) {
            return pose.entry.item.prototype()==candidate.entry.item.prototype() &&
                glm::distance(pose.body.center,candidate.body.center)<.0001f &&
                std::abs(glm::dot(pose.body.rotation,candidate.body.rotation))>.99999f;
        });
        require(found!=actual.end(),"Per-flat seeds must preserve furniture types and poses independently of activation order");
        require(firstIds.insert(pose.entry.item.id()).second && secondIds.insert(found->entry.item.id()).second,
                "Distinct physical furniture must have unique IDs within each world");
        actual.erase(found);
    }
}

void mixedUseResidentialUnits() {
    Fixture fixture(4);
    auto plan=fixture.plan();
    plan.osmBuildingType="apartments";
    plan.activity=viewer::BuildingActivity::Retail;
    plan.activityEvidence="shop=convenience";
    require(viewer::populateApartmentFurniture(plan,plan.apartments.front(),fixture.doors,fixture.collision,fixture.scene,fixture.items,17)>0,
        "A secondary ground-floor activity must not suppress household furnishing in validated residential flats");
}

std::vector<glm::vec2> openDoorApproaches(Fixture& fixture,const viewer::HouseApartment& unit) {
    std::vector<glm::vec2> result;
    const auto floor=fixture.plan().floorHeight(unit.storey);
    const auto& entrance=fixture.doors.panel(unit.entryDoor);
    const glm::vec2 entranceCenter(entrance.center.x,entrance.center.z), entranceNormal(entrance.outward.x,entrance.outward.z);
    const auto inside=entranceCenter-entranceNormal*.55f;
    result.push_back(viewer::house_polygon::contains(unit.polygon,inside) ? inside : entranceCenter+entranceNormal*.55f);
    fixture.doors.setAngle(unit.entryDoor,glm::radians(90.f)*(entrance.inward ? -1.f : 1.f));
    for (const auto& entry : fixture.plan().doors) {
        const auto& door=entry.panel;
        if (entry.storey!=unit.storey) continue;
        const glm::vec2 center(door.center.x,door.center.z), normal(door.outward.x,door.outward.z);
        const bool first=viewer::house_polygon::contains(unit.polygon,center-normal*.55f);
        const bool second=viewer::house_polygon::contains(unit.polygon,center+normal*.55f);
        if (entry.id==unit.entryDoor || !(first && second)) continue;
        fixture.doors.setAngle(entry.id,glm::radians(90.f)*(door.inward ? -1.f : 1.f));
        if (first) result.push_back(center-normal*.55f);
        if (second) result.push_back(center+normal*.55f);
    }
    require(!result.empty() && floor<fixture.plan().ceiling,"Flat routes need installed doorway approaches");
    return result;
}
void requireDoorRoutes(Fixture& fixture,const viewer::HouseApartment& unit,const std::vector<glm::vec2>& targets) {
    const viewer::FPSConfig player;
    const float step=.15f, floor=fixture.plan().floorHeight(unit.storey);
    glm::vec2 low(std::numeric_limits<float>::max()), high(-low);
    for (const auto point : unit.polygon) { low=glm::min(low,point); high=glm::max(high,point); }
    const auto nx=std::size_t(std::ceil((high.x-low.x)/step))+1, nz=std::size_t(std::ceil((high.y-low.y)/step))+1;
    std::vector<signed char> clear(nx*nz,-1);
    const auto point=[&](std::size_t index) { return low+glm::vec2(float(index/nz),float(index%nz))*step; };
    const auto walkable=[&](glm::vec2 p) {
        return viewer::house_polygon::contains(unit.polygon,p) && fixture.collision.contacts(
            {p.x,floor+.04f,p.y},player.radius,player.height,player.skin).empty();
    };
    const auto usable=[&](std::size_t index) {
        if (clear[index]<0) clear[index]=walkable(point(index));
        return clear[index]!=0;
    };
    std::vector<std::size_t> anchors;
    for (const auto target : targets) {
        std::size_t nearest=nx*nz; float distance=.35f;
        for (std::size_t index=0;index<nx*nz;++index) {
            const float d=glm::distance(point(index),target);
            if (d<distance && usable(index)) { nearest=index; distance=d; }
        }
        require(nearest!=nx*nz,"Furniture must leave a player-sized approach inside every room doorway: "+unit.id);
        anchors.push_back(nearest);
    }
    std::vector<bool> visited(nx*nz);
    std::queue<std::size_t> pending; pending.push(anchors.front()); visited[anchors.front()]=true;
    while (!pending.empty()) {
        const auto index=pending.front(); pending.pop();
        const auto visit=[&](std::size_t next) {
            if (!visited[next] && usable(next) && walkable((point(index)+point(next))*.5f)) { visited[next]=true; pending.push(next); }
        };
        if (index>=nz) visit(index-nz);
        if (index+nz<nx*nz) visit(index+nz);
        if (index%nz) visit(index-1);
        if (index%nz+1<nz) visit(index+1);
    }
    for (const auto anchor : anchors) require(visited[anchor],"A furnished flat must retain actual walking routes between its entry and room doors: "+unit.id);
}

void furnishedRoutes(bool cramped) {
    Fixture fixture(4,cramped ? 12.f : 24.f,cramped ? 30.f : 20.f);
    const auto& units=fixture.plan().apartments;
    const auto selected=std::min_element(units.begin(),units.end(),[&](const auto& a,const auto& b) {
        const auto areaA=viewer::house_polygon::area(a.polygon), areaB=viewer::house_polygon::area(b.polygon);
        return cramped ? areaA<areaB : areaA>areaB;
    });
    const bool hasBedroom=std::any_of(selected->rooms.begin(),selected->rooms.end(),[&](const auto room) {
        return fixture.plan().rooms[room].purpose==viewer::HouseRoom::Purpose::Bedroom;
    });
    require(hasBedroom!=cramped,cramped ? "The cramped route fixture must exercise a studio" : "The larger route fixture must exercise a separate bedroom");
    const auto targets=openDoorApproaches(fixture,*selected);
    requireDoorRoutes(fixture,*selected,targets);
    require(viewer::populateApartmentFurniture(fixture.plan(),*selected,fixture.doors,fixture.collision,fixture.scene,fixture.items,17)>0,
        "A representative flat must receive household furnishings");
    requireDoorRoutes(fixture,*selected,targets);
    std::set<std::string> found;
    for (const auto& pose : fixture.items.poses()) found.insert(pose.entry.item.prototype());
    require(found.count(viewer::furnitureItem(viewer::FurnitureKind::Toilet).prototype()) &&
            found.count(viewer::furnitureItem(viewer::FurnitureKind::Washbasin).prototype()),
        "A fitted apartment bathroom must retain both a toilet and washbasin: "+selected->id);
    checkOwnership(fixture);
}
}

int main() {
    try {
        for (const int storeys : {4,8,16}) demandAndPersistence(storeys);
        activationOrder(); mixedUseResidentialUnits(); furnishedRoutes(true); furnishedRoutes(false);
        std::cout<<"Apartment demand furnishing, ownership, persistence and walking-route checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
