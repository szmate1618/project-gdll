#include "shop_fixture.hpp"
#include "section_fixture.hpp"
#include "shop_furnishing.hpp"
#include "collision_box.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "floorplan_layer.hpp"
#include "fps_controller.hpp"
#include "furniture.hpp"
#include "ground_items.hpp"
#include "house_polygon.hpp"
#include "house_navigation.hpp"
#include "interior_objects.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <stdexcept>
#include <utility>

namespace {
void require(bool value,const std::string& message) { if (!value) throw std::runtime_error(message); }
viewer::Model model(float width,float depth,const glm::mat4& transform,const std::string& type,int levels) {
    auto result=shop_fixture::shop(width,depth,transform,type,levels);
    if (type.empty()) result.buildingUses["building_shop"].activityTags.erase("shop");
    return result;
}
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
    Fixture(float width=12,float depth=16,const glm::mat4& transform=glm::mat4(1),
            const std::string& type="convenience",int levels=1)
        : Fixture(model(width,depth,transform,type,levels),"building_shop") {}
    Fixture(viewer::Model input,const std::string& name)
        : source(std::move(input)),physics(std::make_shared<viewer::PhysicsWorld>()),
          doors(viewer::prepareDoorPanels(source),physics),boxes(physics),items(physics),collision(source,{},&doors),
          scene(physics,collision,source.boundsMin,source.boundsMax),floorplans(source,doors,collision),interiors(source,doors,17) {
        collision.setBoxes(&boxes);
        collision.setItemBoxes(&items.collisionBodies());
        floorplans.pinBuildings({name}); floorplans.update({});
        require(floorplans.residentCount()==1,"Shop fixture must generate a resident interior");
        require(plan().shop!=viewer::HouseFloorplan::ShopKind::None,"Shop fixture must retain explicit shop specialization");
    }
    const viewer::HouseFloorplan& plan() const { return floorplans.resident().begin()->second; }
    std::size_t populate(std::uint32_t seed=17) {
        return viewer::populateShopFurniture(plan(),doors,collision,scene,items,seed);
    }
};
std::string prototype(viewer::FurnitureKind kind) { return viewer::furnitureItem(kind).prototype(); }
std::map<std::string,int> kinds(const Fixture& fixture) {
    std::map<std::string,int> result;
    for (const auto& pose : fixture.items.poses()) ++result[pose.entry.item.prototype()];
    return result;
}
void placement(Fixture& fixture) {
    const auto count=fixture.populate();
    require(count==fixture.items.count() && count>=15 && count<=80,"A shop must receive bounded physical fixtures and separately movable stock");
    const auto found=kinds(fixture);
    for (const auto kind : {viewer::FurnitureKind::CheckoutCounter,viewer::FurnitureKind::CashRegister,
            viewer::FurnitureKind::ShopShelf,viewer::FurnitureKind::ShopGondola,viewer::FurnitureKind::ProductPacket})
        require(found.count(prototype(kind)),"A representative sales floor is missing "+prototype(kind));
    require(found.at(prototype(viewer::FurnitureKind::CheckoutCounter))==1 && found.at(prototype(viewer::FurnitureKind::CashRegister))==1,
        "Connected shop rooms must share one checkout and separately movable register");
    const bool convenience=fixture.plan().shop==viewer::HouseFloorplan::ShopKind::Convenience;
    require(bool(found.count(prototype(viewer::FurnitureKind::ShopRefrigerator)))==convenience,
        "Only convenience/grocery profiles receive a refrigerated display");
    for (const auto kind : {viewer::FurnitureKind::Bed,viewer::FurnitureKind::Sofa,viewer::FurnitureKind::Cooker,
            viewer::FurnitureKind::TeddyBear})
        require(!found.count(prototype(kind)),"Retail rooms must not inherit household furniture");
    bool wc=false,stock=false;
    for (const auto& room : fixture.plan().rooms) {
        wc|=room.purpose==viewer::HouseRoom::Purpose::StaffToilet;
        stock|=room.purpose==viewer::HouseRoom::Purpose::Stockroom;
    }
    if (wc) require(found.count(prototype(viewer::FurnitureKind::Toilet)) && found.count(prototype(viewer::FurnitureKind::Washbasin)),
        "A fitted staff toilet must receive its sanitary fixtures");
    if (stock) require(found.count(prototype(viewer::FurnitureKind::StockCarton)),"A fitted stockroom must receive separate cartons");

    viewer::CollisionWorld structure(fixture.source,{},&fixture.doors);
    structure.setRuntimeGeometry(fixture.plan().structure);
    std::set<viewer::ItemId> ids;
    for (const auto& pose : fixture.items.poses()) {
        require(ids.insert(pose.entry.item.id()).second && pose.entry.item.id() && !pose.entry.item.prototype().empty(),
            "Shop objects need distinct instance identities under stable native prototypes");
        const viewer::CollisionBox bounds{pose.body.center,pose.body.halfExtents,pose.body.rotation};
        require(structure.contacts(bounds,.005f).empty(),"Shop objects must initially clear walls, floors and closed doors");
        const viewer::HouseRoom* owner=nullptr;
        for (const auto& room : fixture.plan().rooms) if (room.storey==0 &&
                viewer::house_polygon::contains(room.polygon,{pose.body.center.x,pose.body.center.z})) { owner=&room; break; }
        require(owner && (owner->purpose==viewer::HouseRoom::Purpose::SalesFloor || owner->purpose==viewer::HouseRoom::Purpose::Stockroom ||
            owner->purpose==viewer::HouseRoom::Purpose::StaffToilet),"Every new body must belong to an explicitly assigned ground-floor shop room");
        const auto type=pose.entry.item.prototype();
        if (type==prototype(viewer::FurnitureKind::Toilet) || type==prototype(viewer::FurnitureKind::Washbasin))
            require(owner->purpose==viewer::HouseRoom::Purpose::StaffToilet,"Toilets and basins belong in the staff WC");
        if (type==prototype(viewer::FurnitureKind::StockCarton))
            require(owner->purpose==viewer::HouseRoom::Purpose::Stockroom,"Stock cartons belong in the stockroom");
        require(pose.body.center.y+pose.body.halfExtents.y<fixture.plan().ceilingHeight(0)-.05f,
            "Shop stock must clear the ground-floor ceiling");
    }
}
std::vector<glm::vec2> openApproaches(Fixture& fixture) {
    std::vector<glm::vec2> result;
    const auto append=[&](std::size_t id,const viewer::DoorPanel& panel) {
        fixture.doors.setAngle(id,panel.inward ? -1.5707963f : 1.5707963f);
        for (const float side : {-1.f,1.f}) {
            const auto p=panel.center+panel.outward*(side*.55f);
            for (const auto& room : fixture.plan().rooms) if (room.storey==0 &&
                viewer::house_polygon::contains(room.polygon,{p.x,p.z})) { result.push_back({p.x,p.z}); break; }
        }
    };
    std::set<std::size_t> ids;
    for (const auto& room : fixture.plan().rooms) if (room.storey==0) for (const auto id : room.entrances)
        if (ids.insert(id).second) append(id,fixture.doors.panel(id));
    for (const auto& door : fixture.plan().doors) if (door.storey==0 && ids.insert(door.id).second) append(door.id,door.panel);
    require(result.size()>=2,"The route fixture must cover both public exterior door approaches");
    return result;
}
void walkingRoutes(const Fixture& fixture,const std::vector<glm::vec2>& targets) {
    const viewer::FPSConfig player;
    const float step=.14f,floor=fixture.plan().floorHeight(0);
    glm::vec2 low(std::numeric_limits<float>::max()),high(-low);
    for (const auto p : fixture.plan().footprint) { low=glm::min(low,p); high=glm::max(high,p); }
    const auto nx=static_cast<std::size_t>(std::ceil((high.x-low.x)/step))+1;
    const auto nz=static_cast<std::size_t>(std::ceil((high.y-low.y)/step))+1;
    std::vector<signed char> clear(nx*nz,-1);
    const auto point=[&](std::size_t index) { return low+glm::vec2(float(index/nz),float(index%nz))*step; };
    const auto walkable=[&](glm::vec2 p) {
        return fixture.plan().contains(p) && fixture.collision.contacts({p.x,floor+.04f,p.y},player.radius,player.height,player.skin).empty();
    };
    const auto usable=[&](std::size_t index) {
        if (clear[index]<0) clear[index]=walkable(point(index));
        return clear[index]!=0;
    };
    std::vector<std::size_t> anchors;
    for (const auto target : targets) {
        float best=.30f; auto chosen=nx*nz;
        for (std::size_t index=0;index<nx*nz;++index) if (glm::distance(point(index),target)<best && usable(index)) {
            best=glm::distance(point(index),target); chosen=index;
        }
        require(chosen<nx*nz,"Each shop door needs a standing-player approach"); anchors.push_back(chosen);
    }
    std::vector<bool> reached(nx*nz); std::queue<std::size_t> pending;
    pending.push(anchors.front()); reached[anchors.front()]=true;
    while (!pending.empty()) {
        const auto index=pending.front(); pending.pop();
        const auto visit=[&](std::size_t next) {
            if (!reached[next] && usable(next) && walkable((point(index)+point(next))*.5f)) { reached[next]=true; pending.push(next); }
        };
        if (index>=nz) visit(index-nz);
        if (index+nz<nx*nz) visit(index+nz);
        if (index%nz) visit(index-1);
        if (index%nz+1<nz) visit(index+1);
    }
    for (const auto index : anchors) require(reached[index],"Physical aisles must connect both public entrances and staff rooms");
}
void supportedStock(Fixture& fixture) {
    std::map<std::uint64_t,float> initial;
    for (const auto& pose : fixture.items.poses()) {
        const auto type=pose.entry.item.prototype();
        if (type==prototype(viewer::FurnitureKind::ProductPacket) || type==prototype(viewer::FurnitureKind::CashRegister) ||
            (type==prototype(viewer::FurnitureKind::StockCarton) && pose.body.center.y-pose.body.halfExtents.y>fixture.plan().floorHeight(0)+.12f))
            initial[pose.entry.id]=pose.body.center.y;
    }
    require(initial.size()>=8,"Stocking checks must exercise independent shelf goods and a register");
    for (int frame=0;frame<120;++frame) { fixture.items.prepare(fixture.scene,&fixture.doors); fixture.physics->step(1.f/60); }
    for (const auto& pose : fixture.items.poses()) if (initial.count(pose.entry.id))
        require(std::abs(pose.body.center.y-initial.at(pose.entry.id))<.09f,"Shelf goods must settle on actual physical boards rather than drop to the floor");
}
void ordinary(const glm::mat4& transform,const std::string& type,bool settle) {
    Fixture fixture(12,16,transform,type);
    const auto targets=openApproaches(fixture);
    walkingRoutes(fixture,targets);
    placement(fixture);
    walkingRoutes(fixture,targets);
    if (settle) supportedStock(fixture);
}
std::map<std::string,viewer::BoxPose> placements(const Fixture& fixture) {
    std::map<std::string,viewer::BoxPose> result;
    // Compare each prototype in spawn order. Separate worlds issue distinct instance IDs.
    for (const auto& pose : fixture.items.poses())
        result.emplace(pose.entry.item.prototype() + "_" + std::to_string(pose.entry.id), pose.body);
    return result;
}
void repeatable() {
    Fixture a,b,c;
    a.populate(17); b.populate(17); c.populate(43);
    const auto first=placements(a),same=placements(b),other=placements(c);
    require(first.size()==same.size(),"A shop identity and seed must reproduce its fixture count");
    bool differs=first.size()!=other.size();
    for (const auto& [id,pose] : first) {
        const auto found=same.find(id);
        require(found!=same.end() && found->second.center==pose.center && found->second.rotation==pose.rotation,
            "Fresh shops with the same identity and seed must reproduce native instances and poses");
        const auto changed=other.find(id);
        differs|=changed==other.end() || changed->second.center!=pose.center || changed->second.rotation!=pose.rotation;
    }
    require(differs,"A different shop seed should vary an adequately sized store");
    auto unclassified=a.plan(); unclassified.shop=viewer::HouseFloorplan::ShopKind::None;
    require(viewer::populateShopFurniture(unclassified,a.doors,a.collision,a.scene,a.items,17)==0,
        "A generic utility fallback must not acquire groceries without shop metadata");
}
void smallAndUpperRooms() {
    Fixture small(4,5);
    require(small.populate()>0 && small.items.count()<=80,"Compact shops should retain safe bounded furnishings");
    const auto targets=openApproaches(small); walkingRoutes(small,targets);
    Fixture upper(12,16,glm::mat4(1),"convenience",2);
    require(upper.populate()>0 && !upper.plan().upperFloors.empty(),"Explicit upper floors must coexist with ground retail contents");
    for (const auto& pose : upper.items.poses()) require(pose.body.center.y+pose.body.halfExtents.y<upper.plan().upperFloors.front(),
        "Unspecified upper rooms must not receive ground-floor shop goods");
}
void compactSalesShelving() {
    Fixture fixture(8,9);
    require(fixture.populate(42)>0,"A compact convenience store must receive physical furnishings");
    const auto found=kinds(fixture);
    const auto shelves=found.find(prototype(viewer::FurnitureKind::ShopShelf));
    require(shelves!=found.end() && shelves->second>=2,
        "A compact store with usable wall space should receive multiple retail racks");
    require(fixture.items.count()<=80,"Additional compact-store racks must retain the shared item budget");
}
void lifecycle() {
    Fixture fixture;
    const auto observer=fixture.doors.panel(0).center;
    const auto furnish=[&] {
        return fixture.interiors.furnish(fixture.floorplans,fixture.collision,fixture.scene,fixture.boxes,fixture.items,512,{observer});
    };
    require(furnish()>0 && fixture.boxes.count()==0,"Shop furnishings must take priority over generic crate clutter");
    const auto before=fixture.items.poses();
    const auto moved=std::find_if(before.begin(),before.end(),[](const auto& pose) {
        return pose.entry.item.prototype()==prototype(viewer::FurnitureKind::CashRegister);
    });
    require(moved!=before.end(),"Lifecycle fixture needs a separately movable register");
    const auto movedId=moved->entry.id;
    const auto movedCenter=moved->body.center+glm::vec3(.12f,0,.08f);
    fixture.items.collisionBodies().setPose(moved->body.index,movedCenter,moved->body.rotation);
    const auto removedId=before.front().entry.id==movedId ? before.back().entry.id : before.front().entry.id;
    require(fixture.items.erase(removedId),"Shop fixture must allow removal of a collected object");
    const auto remaining=fixture.items.count();
    require(furnish()==0 && fixture.items.count()==remaining,"Repeated updates must not refill a visited shop");
    fixture.floorplans.pinBuildings({});
    std::vector<glm::vec3> supports; fixture.items.appendPhysicsSupportPositions(supports);
    fixture.floorplans.update({{1000,1.7f,1000}},supports);
    require(fixture.floorplans.residentCount()==1,"Resting shop contents must retain their supporting floor");
    fixture.floorplans.update({observer});
    require(furnish()==0 && fixture.items.count()==remaining,"Returning to a shop must preserve moved and collected contents");
    const auto returned=fixture.items.poses();
    const auto same=std::find_if(returned.begin(),returned.end(),[&](const auto& pose) { return pose.entry.id==movedId; });
    require(same!=returned.end() && same->body.center==movedCenter,"Shop reentry must preserve an authoritative moved pose");
    for (const auto& pose : fixture.items.poses()) fixture.items.erase(pose.entry.id);
    fixture.floorplans.update({{1000,1.7f,1000}});
    require(fixture.floorplans.residentCount()==0,"Clearing shop contents must release otherwise unused streamed floors");
    fixture.doors.setAngle(0,.7f); fixture.floorplans.update({observer});
    require(fixture.floorplans.residentCount()==1 && furnish()==0 && fixture.items.count()==0 && fixture.boxes.count()==0,
        "Regenerating an emptied shop must not respawn its merchandise or replace it with crates");
    fixture.interiors.resetFurniture();
    require(furnish()>0 && fixture.boxes.count()==0,"Mission resets must permit fresh shop furnishing after cleared contents");
}
void graphRoutes(Fixture& fixture,const viewer::HouseNavigationGraph& graph) {
    const viewer::Model empty;
    viewer::CollisionWorld props(empty);
    props.setItemBoxes(&fixture.items.collisionBodies());
    const auto clear=[&](glm::vec3 point) {
        require(props.contacts(point+glm::vec3(0,.003f,0),.30f,1.8f,.005f).empty(),
            "Shop fixtures must preserve the exact runtime AI graph and standing node positions");
    };
    for (const auto& node : graph.nodes()) if (node.storey==0) clear(node.point);
    for (std::size_t from=0;from<graph.edges().size();++from) for (const auto& edge : graph.edges()[from]) {
        if (edge.to<=from || graph.nodes()[from].storey!=0 || graph.nodes()[edge.to].storey!=0) continue;
        for (std::size_t segment=1;segment<edge.points.size();++segment) {
            const auto a=edge.points[segment-1],b=edge.points[segment];
            const int samples=std::max(1,int(std::ceil(glm::distance(a,b)/.08f)));
            for (int sample=0;sample<=samples;++sample) clear(glm::mix(a,b,float(sample)/samples));
        }
    }
    props.setItemBoxes(nullptr);
}
void connectedSections() {
    auto fringe=section_fixture::building({{0,0},{0,8},{10,8},{10,.95f},{20,.95f},{20,0}},{},
        {{{{0,0},{0,8},{10,8},{10,0}},3.5f},{{{10,0},{10,.95f},{20,.95f},{20,0}},3.5f}}, {15,0});
    std::vector<viewer::Model> models;
    models.push_back(std::move(fringe)); models.push_back(section_fixture::lShape(1));
    models.push_back(section_fixture::courtyard(1));
    for (std::size_t index=0;index<models.size();++index) {
        models[index].buildingUses["building_sections"]={"retail","1",{{"shop","convenience"}}};
        Fixture fixture(std::move(models[index]),"building_sections");
        require(fixture.plan().rooms.size()>1 && fixture.plan().doors.empty(),
            "The routing regression must exercise shared component hubs in an open complex shop");
        const viewer::HouseNavigationGraph graph(fixture.plan(),fixture.doors,fixture.collision,0);
        std::vector<std::size_t> entrances;
        for (const auto& room : fixture.plan().rooms) entrances.insert(entrances.end(),room.entrances.begin(),room.entrances.end());
        require(graph.reachesAllRooms(entrances),"A complex shop must start with supported routes through all sections");
        require(fixture.populate(42)>0 && fixture.items.count()<=80,"Complex shops must retain bounded physical contents");
        graphRoutes(fixture,graph);
        if (index==0) {
            const auto found=kinds(fixture);
            require(found.count(prototype(viewer::FurnitureKind::CheckoutCounter)) &&
                    found.count(prototype(viewer::FurnitureKind::CashRegister)) &&
                    found.count(prototype(viewer::FurnitureKind::ShopRefrigerator)),
                "A narrow entrance section must allow checkout and refrigeration in a connected sales room");
        }
    }
}
}

int main() {
    try {
        ordinary(glm::mat4(1),"convenience",true);
        const auto transform=glm::translate(glm::mat4(1),glm::vec3(43,5,-28))*
            glm::rotate(glm::mat4(1),glm::radians(31.f),glm::vec3(0,1,0))*glm::scale(glm::mat4(1),glm::vec3(-1,1,1));
        ordinary(transform,"convenience",false); ordinary(glm::mat4(1),"",false);
        repeatable(); smallAndUpperRooms(); compactSalesShelving(); lifecycle(); connectedSections();
        std::cout << "Shop fixture placement, physical stock support, clear routes and deterministic contents passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
