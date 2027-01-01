#include "window_fixture.hpp"
#include "box_layer.hpp"
#include "axe_combat.hpp"
#include "sword_combat.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "floorplan_layer.hpp"
#include "physics_scene.hpp"
#include "model_merge.hpp"
#include "player_interaction.hpp"
#include "window_layer.hpp"
#include "window_shards.hpp"
#include "window_save.hpp"
#include <fstream>
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
const glm::vec3 inward(0,0,-1);
struct House {
    Model model;
    std::shared_ptr<PhysicsWorld> physics=std::make_shared<PhysicsWorld>();
    DoorLayer doors;
    BoxLayer boxes{physics};
    CollisionWorld world;
    explicit House(bool paired=true,const glm::mat4& transform=glm::mat4(1))
        : model(window_fixture::house(paired,transform)),doors(prepareDoorPanels(model),physics),world(model,{},&doors) {
        world.enableWindows(model);
        require(world.windows() && world.windows()->size()==4,"indexed window extraction");
        world.windows()->setObservers({{{2,1.5f,7}}});
    }
};
void zombieWalls() {
    House h;
    auto& w=*h.world.windows();
    const auto left=w.leaf(4).center;
    const auto standing=[&](glm::vec3 center,ContactPolicy policy) {
        return h.world.contacts(center-glm::vec3(0,.9f,0),.1f,1.8f,0,.05f,policy);
    };
    const auto closed=standing(left,ContactPolicy::zombie);
    require(!closed.empty(),"closed window blocks standing body");
    require(h.world.shootWindow(left-inward,inward,1.73f,60),"break flush pane");
    for (auto policy:{ContactPolicy::zombie,ContactPolicy::zombieEnvironment}) {
        const auto contacts=standing(left,policy);
        require(contacts.size()==closed.size(),"same walking wall after break");
        for (std::size_t i=0;i<contacts.size();++i)
            require(contacts[i].point==closed[i].point && contacts[i].normal==closed[i].normal &&
                    contacts[i].depth==closed[i].depth,"walking contacts use original wall triangles");
    }
    require(h.world.lineOfSight(left-inward,left+inward),"walking wall leaves sight open");
    require(h.world.contacts(left-glm::vec3(0,.15f,0),.09f,.3f,0,0,ContactPolicy::zombie).empty(),
            "small probes still fit the opening");
    w.setAngle(5,90);
    const auto right=w.leaf(5);
    require(!standing(right.center,ContactPolicy::zombie).empty(),"inside walker hits open leaf");
    require(h.world.shootWindow(right.center+right.outward*.2f,-right.outward,1.73f,61),"break open leaf");
    const auto rail=right.point(-right.width*.5f+right.rail*.5f,0);
    require(!standing(rail,ContactPolicy::zombieEnvironment).empty(),"inside walker hits swung rail");
    w.setAngle(5,0);
    require(standing(rail,ContactPolicy::zombie).empty(),"closed rail leaves room clear");
    w.setAngle(4,90);
    w.reset();
    require(w.nearbySwung(left-2.f,left+2.f).empty(),"reset clears swung panels");
    h.doors.setAngle(0,glm::radians(90.f));
    require(standing(h.doors.panel(0).center,ContactPolicy::zombie).empty(),"doorway remains passable");

    House tall(false,glm::scale(glm::mat4(1),{1,2,1}));
    auto& layer=*tall.world.windows();
    const auto center=layer.leaf(4).center;
    layer.setAngle(4,90);
    require(tall.world.contacts(center-glm::vec3(0,.9f,0),.3f,1.8f,0,.05f,ContactPolicy::zombie).empty(),
            "body-height windows keep detailed collision");
    layer.setAngle(4,0);
    require(layer.blocksWalkingHeight(1.8f),"closing tall window restores walking shortcut");
}
void shots() {
    House h;
    auto& w=*h.world.windows();
    const auto left=w.leaf(4).center, right=w.leaf(5).center;
    require(left.x<right.x && left.z==6 && left.y<2,"left and right viewed from outside");
    const auto clear=[&](glm::vec3 p){ return h.world.lineOfSight(p-inward,p+inward); };
    const auto contacts=[&](glm::vec3 p){ return !h.world.contacts(p-glm::vec3(0,.15f,0),.09f,.3f).empty(); };
    require(!clear(left) && contacts(left),"intact wall");
    const auto far=left-200.f*inward;
    require(!h.world.shootWindow(far,inward,1.732f,60),"other observer cannot extend shooter range");
    require(!h.world.shootWindow(w.opening(4).center-inward,inward,1.732f,60),"closed meeting stiles");
    require(h.world.shootWindow(far,inward,11.43f,60),"scoped detail range");
    require(w.state(4).broken() && !w.state(5).broken(),"independent glass");
    const auto breaks = w.takeBreaks();
    require(breaks.size() == 1 && glm::distance(breaks.front(), left) < .001f, "Missing or misplaced break");
    require(!w.shatter({4,left,1,true},inward,61) && w.takeBreaks().empty(), "Repeated hit replayed a break");
    const auto saved = w.state(4);
    w.reset();
    w.apply(saved);
    require(w.takeBreaks().empty(), "Restoring a broken window made a fresh sound");
    require(clear(left) && !clear(right) && !clear(w.opening(4).center),"independent sight lines");
    require(!contacts(left) && contacts(right),"capsule collision through one half only");
    require(!h.world.lineOfSight(far,left+inward,1.732f),"solid distant alternative");
    w.setObservers({{far}});
    require(contacts(left) && !w.impact(right,inward,10,5,80),"off-LOD impacts and wall");
    w.setObservers({{left-inward}});
    require(!contacts(left),"recover broken glass on return");
    w.setAngle(5,70);
    const auto moved=w.leaf(5);
    require(clear(right) && contacts(moved.center),"rotated panel occupies new position");
    require(h.world.shootWindow(moved.center+moved.outward*.25f,-moved.outward,1.732f,90),"shot on swung leaf");
    w.setAngle(5,0);
    require(w.state(5).breakAngle==7000 && clear(right) && clear(left),"closing broken frame");
    w.reset();
    require(w.takeBreaks().empty(), "Reset retained a pending glass break");
    require(!clear(left) && !clear(right) && !w.hasCutouts(),"restore defaults");
    House single(false,glm::rotate(glm::mat4(1),.7f,{0,1,0}));
    auto& layer=*single.world.windows();
    const auto panel=layer.leaf(4);
    require(!layer.present(5) && panel.width>1,"transformed single");
    require(single.world.shootWindow(panel.center+panel.outward,-panel.outward,1.73f,60),"single hit");
    for (float x:{-.32f,.32f}) {
        const auto p=panel.point(x,0);
        require(single.world.lineOfSight(p+panel.outward,p-panel.outward),"single completely broken");
    }
}
void splitDraws() {
    auto model=house_fixture::house();
    CollisionWorld world(model);
    world.enableWindows(model);
    auto& w=*world.windows();
    const auto p=w.leaf(4).center;
    w.setObservers({{p-inward}});
    require(world.shootWindow(p-inward,inward,1.732f,60) && world.lineOfSight(p-inward,p+inward),
            "split glass draws did not share wall collision");
    const auto q=w.leaf(6).center;
    require(!world.lineOfSight(q-inward,q+inward),"different storey lost its glass");
}
void cachedMasonry() {
    House h;
    auto& w=*h.world.windows();
    const auto left=w.leaf(4).center, right=w.leaf(5).center;
    const auto blocked=[&](glm::vec3 point) {
        const bool capsule=!h.world.contacts(point-glm::vec3(0,.15f,0),.09f,.3f).empty();
        const bool box=!h.world.contacts(CollisionBox{point,glm::vec3(.06f),glm::quat(1,0,0,0)}).empty();
        require(capsule==box,"box and capsule disagree on cached wall");
        return capsule;
    };
    w.setAngle(4,75);
    require(!blocked(left) && blocked(right),"cut only the open side");
    const auto faces=h.world.staticFaces(left-glm::vec3(.2f),left+glm::vec3(.2f));
    const auto source=std::find_if(faces.begin(),faces.end(),[](const auto& face){return face.windowWall!=SIZE_MAX;});
    require(source!=faces.end(),"missing wall face");
    const auto* cuts=w.masonry(*source);
    require(cuts && w.masonry(*source)==cuts,"static face was not reused");
    w.setAngle(4,90);
    w.setObservers({{{0,0,400}},{left-inward}});
    require(w.masonry(*source)==cuts && !blocked(left),"moving a sash or a second observer recut the opening");
    w.setAngle(5,90);
    const auto middle=w.opening(4).center;
    require(!blocked(right) && !blocked(left) && !blocked(middle),"second leaf left masonry in the opening");
    w.setAngle(4,0);
    require(blocked(left) && blocked(middle) && !blocked(right),"closed aperture was retained");
    w.setObservers({});
    require(!w.masonry(*source) && blocked(right),"no observers should use solid wall");
    w.setObservers({{left-inward}});
    require(!blocked(right),"failed to reconstruct visible opening");
    w.reset();
    require(blocked(right) && !w.masonry(*source),"reset retained cached wall");
}
void meetingStiles() {
    House h(true,glm::rotate(glm::mat4(1),.7f,{0,1,0}));
    auto& w=*h.world.windows();
    const auto& opening=w.opening(4);
    const auto middle=opening.center, normal=opening.outward();
    for (auto id : {4u,5u}) {
        const auto side=id==4 ? -1.f : 1.f;
        const auto closed=w.leaf(id,0);
        require(glm::distance(closed.point(-side*.5f*closed.width,0),middle)<.0001f,
                "Closed leaf does not meet its partner");
        const auto pick=[&](float offset) {
            const auto eye=middle-normal+side*offset*opening.right();
            return w.pick(eye,normal,1.5f,true);
        };
        const auto edge=pick(.006f), rail=pick(.052f), glass=pick(.07f);
        require(edge && edge->id==id && !edge->glass && rail && !rail->glass && glass && glass->glass,
                "The moving frame must own its half of the center strip without moving the glass");
    }
    w.setAngle(5,90);
    w.setAngle(4,90);
    require(h.world.lineOfSight(middle+normal,middle-normal) &&
            !h.world.staticSurface(middle-normal,middle+normal),"Ray hit the seam of a rotated pair");
    require(h.world.contacts(CollisionBox{middle,glm::vec3(.36f),glm::quat(1,0,0,0)}).empty(),
            "Solid geometry remained between the swung leaves");
    for (auto id : {4u,5u}) {
        const auto leaf=w.leaf(id);
        const auto sign=id==4 ? 1.f : -1.f;
        const auto edge=leaf.point(sign*(.5f*leaf.width-.006f),0);
        const auto sight=[&] { return h.world.lineOfSight(edge+.1f*leaf.outward,edge-.1f*leaf.outward); };
        const auto contact=[&] {
            return !h.world.contacts(CollisionBox{edge,glm::vec3(.004f),glm::quat(1,0,0,0)}).empty();
        };
        require(!sight() && contact(),"Opening did not move the solid meeting edge with the leaf");
        w.apply({id,9000,9000,128,128});
        require(sight() && !contact(),"Broken leaf retained its meeting edge");
    }
    require(h.world.lineOfSight(middle-normal,middle+normal),"Broken swung frames filled the center");
    w.setAngle(4,0);
    w.setAngle(5,0);
    require(h.world.lineOfSight(middle-normal,middle+normal),"Closing broken leaves restored the meeting rails");
}
void brokenPair() {
    House h(true,glm::rotate(glm::mat4(1),.7f,{0,1,0}));
    auto& w=*h.world.windows();
    const auto& opening=w.opening(4);
    const auto middle=opening.center, normal=opening.outward(), right=opening.right();
    const auto clear=[&](glm::vec3 p) {
        return h.world.lineOfSight(p+normal,p-normal) && !h.world.staticSurface(p-normal,p+normal) &&
               !w.pick(p-normal,normal,1.5f,true);
    };
    const auto shoot=[&](unsigned id) {
        require(h.world.shootWindow(w.leaf(id).center+normal,-normal,1.73f,60),"Could not break closed pane");
    };
    const auto capsuleBlocked=[&] {
        return !h.world.contacts(middle-glm::vec3(0,.3f,0),.25f,.6f).empty();
    };
    shoot(5);
    require(clear(middle+.02f*right) && !clear(middle-.02f*right) && !clear(w.leaf(4).center) && capsuleBlocked(),
            "First break should remove just the struck side of the meeting frame");
    shoot(4);
    require(clear(middle) && clear(middle-.02f*right) && clear(middle+.02f*right),
            "Broken pair retained a center ray or grip target");
    require(!capsuleBlocked() &&
            h.world.contacts(CollisionBox{middle,glm::vec3(.3f),glm::quat(1,0,0,0)}).empty(),
            "Broken pair retained a center collider");
    for (auto offset : {right,-right,glm::vec3(0,1,0),glm::vec3(0,-1,0)}) {
        const auto frame=middle+.54f*offset;
        const auto hit=w.pick(frame-normal,normal,1.5f,true);
        require(hit && !hit->glass && !h.world.lineOfSight(frame+normal,frame-normal) &&
                !h.world.contacts(CollisionBox{frame,glm::vec3(.005f),glm::quat(1,0,0,0)}).empty(),
                "Breaking the meeting edges removed a perimeter rail");
    }
}
void sharedWall() {
    // At a party wall the rear pane of the second house and the front
    // pane of the first are coplanar. Reverse their BVH input order too.
    for (bool reverse:{false,true}) {
        auto first=window_fixture::house();
        auto second=window_fixture::house(false,glm::translate(glm::mat4(1),{5.2f,0,12}));
        if (reverse) std::swap(first,second);
        appendStaticModel(first,std::move(second));
        CollisionWorld world(first);
        world.enableWindows(first);
        const auto& layer=*world.windows();
        const auto id=reverse?12u:4u;
        const auto p=layer.leaf(id).center;
        require(world.shootWindow(p-inward,inward,1.732f,60) && layer.state(id).broken(),
                "coplanar wall selected the wrong facade");
        require(!world.lineOfSight(p-inward,p+inward),"neighboring building lost its wall");
    }
}
void inwardHinges() {
    for (bool paired:{false,true}) {
        House h(paired,glm::rotate(glm::mat4(1),.7f,{0,1,0}));
        auto& w=*h.world.windows();
        const auto& opening=w.opening(4);
        for (auto id=4u;id<=(paired?5u:4u);++id) {
            const auto closed=w.leaf(id);
            const auto hingeX=(id==4?-.5f:.5f)*closed.width;
            w.setAngle(id,90);
            const auto open=w.leaf(id);
            require(glm::distance(closed.point(hingeX,0),open.point(hingeX,0))<.0001f,"moving hinge");
            require(glm::dot(open.point(-hingeX,0)-opening.center,opening.outward())<-.99f*closed.width,
                    "free edge did not swing fully into room");
            const auto blocked=[&](glm::vec3 p) {
                return !h.world.contacts(p-glm::vec3(0,.1f,0),.035f,.2f).empty();
            };
            require(blocked(open.center) && !blocked(open.center+opening.outward()*open.width),
                    "swung panel collision must follow the indoor pose");
        }
    }
}
void handling() {
    House h;
    auto& w=*h.world.windows();
    PlayerInteraction hands;
    Camera camera;
    const auto grip=[&](bool outside){
        camera.setPosition(w.leaf(4,0).center+inward*(outside?-1.f:1.f));
        camera.setOrientation(outside?-90:90,0);
        return hands.press(Hand::Left,camera,h.doors,h.boxes,h.world,0);
    };
    require(!grip(true),"outside opened a closed latch");
    require(grip(false) && hands.grabbedWindow()==4,"inside handle");
    const auto start=camera.position();
    camera.setPosition(start+inward*.25f);
    hands.update(camera,.1f,h.doors,h.boxes,h.world,.1);
    require(w.state(4).angle==2000 && w.leaf(4).center.z<6,"stepping back must pull the window inside");
    camera.setPosition(start);
    hands.look(camera,0,-180); hands.update(camera,.4f,h.doors,h.boxes,h.world,.5);
    require(camera.pitchDegrees()==0,"Pulling the window must keep the camera level");
    require(w.state(4).angle==9000 && !w.state(5).angle,"indoor handle must open the full 90 degrees");
    hands.look(camera,0,120); hands.update(camera,.3f,h.doors,h.boxes,h.world,.8);
    hands.release(Hand::Left,camera,h.doors,h.boxes,h.world,.8);
    require(w.state(4).angle==3000 && w.leaf(4).center.z<6 && !w.state(5).angle,"separate inward left hinge");
    const auto right=w.leaf(5);
    require(!w.pick(right.center+right.outward,-right.outward,1.5f,true),"ajar left leaf unlocked closed right leaf");
    require(grip(true),"outside can reach ajar sash");
    hands.look(camera,0,30); hands.update(camera,.2f,h.doors,h.boxes,h.world,1);
    require(w.state(4).angle==4500,"outside can push an ajar sash further");
    hands.look(camera,0,-90); hands.update(camera,.2f,h.doors,h.boxes,h.world,1.2);
    require(!w.state(4).angle && !w.hasCutouts() && !hands.grabbing(),"outside grip released on closing");
    require(!grip(true) && grip(false),"only the indoor handle can reopen the latch");
}
void debris() {
    House h;
    auto& w=*h.world.windows();
    FloorplanLayer floors(h.model,h.doors,h.world);
    const auto p=w.leaf(6).point(.12f,.2f), eye=p-inward;
    floors.update({eye});
    require(!floors.residentCount(),"closed house starts unloaded");
    require(h.world.shootWindow(eye,inward,1.732f,60),"upstairs shot");
    floors.update({eye});
    require(floors.residentCount()==1,"nearby broken window loads interior");
    WindowShards glass;
    glass.update(h.world,&floors,eye,1);
    const auto& vertices=glass.mesh().vertices;
    require(vertices.size()==72,"eight fragments");
    for (std::size_t i=0;i<vertices.size();i+=9)
        require(glm::distance(vertices[i].position,p)<.005f,"cracks originate at impact");
    glass.update(h.world,&floors,eye,5);
    const auto before=vertices;
    w.setAngle(6,40);
    require(!glass.update(h.world,&floors,eye,6),"moving a broken frame recomputed its settled debris");
    bool upstairs=false, outside=false;
    for (auto v:vertices) {
        if (v.position.z<6 && std::abs(v.position.y-3)<.12f) upstairs=true;
        if (v.position.z>6 && std::abs(v.position.y)<.05f) outside=true;
    }
    require(upstairs && outside,"shards on both upper floor and terrain");
    const auto edge=eye-inward*32.f;
    floors.update({edge});
    glass.update(h.world,&floors,edge,7);
    require(!floors.residentCount() && !glass.mesh().indices.empty() && glass.mesh().indices.size()<72,
            "indoor pieces survived floor eviction within the shard radius");
    for (auto index:glass.mesh().indices)
        require(vertices.at(index).position.z>6,"unloaded indoor glass fell to terrain");
    const auto far=eye-inward*100.f;
    floors.update({far}); glass.update(h.world,&floors,far,10);
    require(!floors.residentCount() && vertices.empty(),"unload while retaining break");
    floors.update({eye}); glass.update(h.world,&floors,eye,20);
    require(vertices.size()==before.size(),"restore debris");
    for (std::size_t i=0;i<before.size();++i)
        require(glm::distance(before[i].position,vertices[i].position)<.0001f,"same settled positions after streaming");
}
void independentFloors() {
    auto model=window_fixture::house();
    appendStaticModel(model,window_fixture::house(false,glm::translate(glm::mat4(1),{27,0,0})));
    DoorLayer doors(prepareDoorPanels(model),std::make_shared<PhysicsWorld>());
    CollisionWorld world(model,{},&doors);
    world.enableWindows(model);
    auto& w=*world.windows();
    FloorplanLayer floors(model,doors,world);
    const auto eye=w.opening(4).center-inward, other=w.opening(12).center-inward;
    w.setObservers({{eye}});
    w.apply({4,0,0,100,100,true});
    w.apply({12,0,0,100,100,true});
    floors.update({eye});
    WindowShards glass;
    glass.update(world,&floors,eye,5);
    const auto& indices=glass.mesh().indices;
    require(floors.residentCount()==1 && indices.size()>72 && indices.size()<144,"initial partial indoor glass");
    const auto first=indices.front();
    floors.update({eye,other});
    glass.update(world,&floors,eye,6);
    require(floors.residentCount()==2 && indices.size()==144,"second interior did not restore indoor glass");
    require(indices.front()==first && glass.changedRanges().size()==1 && glass.changedRanges().front()!=first,
            "loading the second floorplan rebuilt glass at the first house");
}
void cachedDebris() {
    House h;
    auto& w=*h.world.windows();
    WindowShards glass;
    const auto p=w.opening(4).center;
    const auto near=p-inward*39.8f, edge=p-inward*39.96f;
    w.apply({4,0,0,90,130,true});
    w.apply({6,0,0,100,100,false});
    // At the edge the upper opening is just beyond 40 m. Both eye
    // positions are within the same cached spatial query.
    const auto check=[&](glm::vec3 eye,double time,std::size_t changed) {
        require(glass.update(h.world,nullptr,eye,time),"expected shard update");
        require(glass.changedRanges().size()==changed,"settled glass rebuilt unnecessarily");
        WindowShards fresh;
        fresh.update(h.world,nullptr,eye,time);
        const auto& a=glass.mesh();
        const auto& b=fresh.mesh();
        require(a.indices.size()==b.indices.size(),"stale fragment count");
        for (std::size_t i=0;i<a.indices.size();++i) {
            const auto& x=a.vertices.at(a.indices[i]);
            const auto& y=b.vertices.at(b.indices[i]);
            require(x.position==y.position && x.normal==y.normal && x.color==y.color,
                    "recycled range changed shard position or transparent draw order");
        }
    };
    check(near,2,2);
    check(edge,3,0);
    require(glass.indicesChanged() && glass.mesh().indices.size()==72,"leaving range should only trim indices");
    w.apply({5,0,0,180,120,true,240});
    check(edge,4,1);
    check(edge,4.1,1);
    require(!glass.indicesChanged(),"animation reuploaded index buffer");
    check(near,6,2);
    require(!glass.update(h.world,nullptr,near,7),"settled batch should be idle");
    w.apply({4,0,0,20,20,true});
    check(near,8,1);
    w.reset();
    check(near,9,0);
    require(glass.mesh().indices.empty(),"reset retained glass");
}
template<class Combat>
void heavySwing() {
    House h(false);
    auto& w=*h.world.windows();
    Camera camera;
    camera.setPosition(w.leaf(4).center-inward*1.5f);
    camera.setOrientation(-90,0);
    SwordMelee swing;
    Combat combat;
    swing.trigger(true);
    swing.drag({-50,0});
    require(swing.update(1),"start window strike");
    combat.update(swing,camera,2,2,h.world,nullptr,nullptr);
    require(w.state(4).broken(),"heavy swing at glass with no actor target");
}
void autosave(const std::filesystem::path& directory, const std::filesystem::path& map) {
    namespace fs=std::filesystem;
    const auto path=directory/"periodic";
    House source;
    auto& windows=*source.world.windows();
    WindowSave store(&windows,path,map);
    const auto savedAngle=[&] {
        House restored;
        WindowSave loaded(restored.world.windows(),path,map);
        return restored.world.windows()->state(4).angle;
    };
    store.update(0);
    require(!fs::exists(path),"Idle autosave created an empty save");
    windows.setAngle(4,25);
    store.update(4.99);
    require(!fs::exists(path),"Autosave ran before five seconds");
    store.update(5);
    windows.setAngle(4,50);
    store.update(9.99);
    require(savedAngle()==2500,"Autosave did not respect its next deadline");
    // Block the temporary file without making the previous save unreadable.
    const auto blocked=directory/"periodic.tmp";
    fs::create_directory(blocked);
    bool failed=false;
    try { store.update(10); } catch (const std::runtime_error&) { failed=true; }
    require(failed && savedAngle()==2500,"Failed autosave lost the last good window state");
    fs::remove(blocked);
    store.update(10.01);
    require(savedAngle()==5000,"Failed autosave consumed the dirty revision or delayed the retry");
    windows.setAngle(4,0);
    store.flush();
    require(savedAngle()==0,"Final flush failed to remove a closed intact window");
    fs::remove(path);
}
void saves() {
    namespace fs=std::filesystem;
    const auto temp=fs::temp_directory_path()/("gdll-window-test-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    require(fs::create_directory(temp),"create test directory");
    const auto map=temp/"map", path=temp/"glass";
    std::ofstream(map)<<"map data";
    autosave(temp,map);
    House source;
    auto& w=*source.world.windows();
    WindowSave store(&w,path,map);
    w.setAngle(4,37);
    w.shatter({4,w.leaf(4).center,1,true},inward,120);
    w.setAngle(4,0); w.setAngle(5,60);
    store.flush();
    House restored;
    auto& copy=*restored.world.windows();
    WindowSave loaded(&copy,path,map);
    require(!copy.state(4).angle && copy.state(4).broken() && copy.state(4).breakAngle==3700 &&
            !copy.state(4).breakTick && copy.state(5).angle==6000,"reload settled shards and hinges");
    const auto middle=copy.opening(4).center;
    require(restored.world.lineOfSight(middle-inward,middle+inward),"Reload restored the broken center strip");
    w.reset();
    std::ofstream(map)<<"different map";
    bool rejected=false;
    try { WindowSave other(&w,path,map); } catch (const std::runtime_error&) { rejected=true; }
    require(rejected && !w.hasCutouts(),"mismatched map save applied");
    std::ofstream(map)<<"map data";
    std::ofstream(path,std::ios::app)<<"bad data";
    rejected=false;
    try { WindowSave bad(&w,path,map); } catch (const std::runtime_error&) { rejected=true; }
    require(rejected && !w.hasCutouts(),"partial load of damaged save");
    for (const auto* record : {"4 6000 0 0 0 0", "5 9001 0 0 0 0", "5 0 0 128 0 1", "5 0 0 256 50 0", "5 0"}) {
        std::ofstream(path)<<"gdll-windows-1 "<<MapSource(map).sha256()<<" 2\n4 1000 0 0 0 0\n"<<record<<'\n';
        rejected=false;
        try { WindowSave bad(&w,path,map); } catch (const std::runtime_error&) { rejected=true; }
        require(rejected && !w.hasCutouts(),"Bad second record partially applied a valid first window");
    }
    fs::remove(path); fs::remove(map); fs::remove(temp);
}
void physics() {
    House h;
    auto& w=*h.world.windows();
    const auto point=w.leaf(4).center;
    require(!w.impact(point,inward,2,100,1) && !w.impact(point,inward,3,.1f,1),"slow and light impacts");
    PhysicsScene scene(h.physics,h.world,h.model.boundsMin,h.model.boundsMax);
    scene.ensureNear({1,0,4},{4,3,8});
    BoxSpawnMotion throwBox;
    throwBox.mass=2; throwBox.velocity=inward*9.f; throwBox.continuous=true;
    const auto launch=[&](glm::vec3 target) {
        auto id=h.boxes.add(target-inward,glm::vec3(.16f),throwBox);
        for (int i=0;i<16;++i) h.physics->step(1.f/60);
        return h.boxes.pose(id).center.z;
    };
    launch(point);
    require(w.state(4).broken() && !w.state(5).broken(),"Box3D impact breaks struck glass only");
    h.boxes.remove(0);
    require(launch(point)<5.5f,"second box passes through broken opening");
    h.boxes.remove(0);
    w.setObservers({{{2,1.5f,210}}});
    require(launch(point)>6.f,"solid Box3D wall restored outside detail range");
    h.boxes.remove(0);
    w.setObservers({{point-inward}});
    require(launch(point)<5.5f,"Box3D opening restored on return");
    h.boxes.remove(0);
    require(h.world.shootWindow(w.leaf(5).center-inward,inward,1.73f,60),"Break second closed pane");
    require(launch(w.opening(4).center)<5.5f,"Box3D blocked the middle of a broken pair");
    h.boxes.remove(0);
    w.setAngle(4,90);
    w.setAngle(5,90);
    require(launch(w.opening(4).center)<5.5f,"Box3D blocked the middle of an open pair");
}
}
int main() try {
    shots(); brokenPair(); zombieWalls(); splitDraws(); cachedMasonry(); meetingStiles(); sharedWall(); inwardHinges(); handling(); debris(); independentFloors(); cachedDebris(); physics(); saves();
    heavySwing<AxeCombat>(); heavySwing<SwordCombat>();
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
