#include "vehicle_layer.hpp"
#include "collision_world.hpp"
#include "interior_fixture.hpp"
#include "melee_windows.hpp"
#include "melee_swing.hpp"
#include "physics_world.hpp"
#include "player_interaction.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
using Part=VehiclePart;
using V=glm::vec3;
void require(bool ok,const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}
Model street(bool wall) {
    Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model,{-20,0,-20},{-20,0,20},{20,0,20},{20,0,-20},"terrain");
    if (wall) interior_fixture::quad(model,{-1,0,-4},{-1,4,-4},{-1,4,4},{-1,0,4},"building_walls",glm::mat4(1),true);
    interior_fixture::bounds(model);
    return model;
}
struct Car {
    Model model;
    std::shared_ptr<PhysicsWorld> physics=std::make_shared<PhysicsWorld>();
    VehicleLayer cars;
    DoorLayer doors{{},physics};
    BoxLayer boxes{physics};
    CollisionWorld world{model};
    Camera camera;
    PlayerInteraction hands;
    explicit Car(const VehicleConfig& type,bool wall=false):model(street(wall)),cars(physics,{type}) {
        world.setVehicles(&cars);
        cars.add({0,vehiclePivotHeight,0});
    }
    bool grab(V eye,V target) {
        camera.setPosition(eye);
        camera=camera.aimed(target-eye);
        return hands.press(Hand::Left,camera,doors,boxes,world,0);
    }
    void drag(float dy) {
        hands.look(camera,0,dy);
        for (int i=0;i<30;++i) hands.update(camera,1.f/60,doors,boxes,world,i/60.);
        hands.release(Hand::Left,camera,doors,boxes,world,1);
    }
    unsigned travel(Part p) { return cars.panels(0).travel[partIndex(p)]; }
};
void catalog(const VehicleConfig& type) {
    Car c(type);
    const auto& layout=c.cars.panelLayout(0);
    const auto& name=type.id;
    require(!layout.areas.empty(),name+" has no panel fit");
    std::size_t panes=0;
    for (const auto& a:layout.areas) {
        require(glm::length(a.up)>.05f && glm::length(a.across)>.05f && a.left<a.right,
                name+" has a degenerate panel");
        if (!vehicleGlass(a.part)) continue;
        const auto center=a.point(.5f,.5f)+V(0,vehiclePivotHeight,0);
        const auto hit=c.cars.panelHit(center+a.normal()*.14f,-a.normal(),.25f);
        require(hit && hit->part==a.part,name+" cannot target pane "+std::to_string(partIndex(a.part)));
        ++panes;
    }
    require(panes>=(name=="ural_4320"?4u:6u),name+" missing cab windows");
    require((layout.hinges[4].radians>0)==!type.cabin.has_value(),name+" unexpected luggage lid");
    for (unsigned i=0;i<5;++i) if (layout.hinges[i].radians>0) {
        const auto& h=layout.hinges[i];
        c.cars.movePanel(0,Part(i),255);
        const auto m=layout.hingeTransform(Part(i),c.cars.panels(0));
        require(glm::distance(V(m*glm::vec4(h.pivot,1)),h.pivot)<.001f,name+" hinge moved");
        if (i<4) {
            const auto open=V(m*glm::vec4(h.pivot+V(0,0,.5f),1));
            require(std::abs(open.x)>std::abs(h.pivot.x)+.4f,name+" door opened inwards");
        }
    }
}
void grabAndRelease(const VehicleConfig& type) {
    Car c(type);
    const V eye(-1.6f,1.52f,0);
    require(c.grab(eye,{-.59f,1.17f,0}),"Grab driver glass");
    const auto held=c.hands.grabbedPanel();
    require(held && held->second==Part::LeftGlass,"Selected door instead of glass");
    c.drag(-70);
    require(c.travel(Part::LeftGlass)>50 && c.travel(Part::LeftGlass)<200 &&
            !c.travel(Part::FrontLeft) && !c.travel(Part::RightGlass),"Partial pull affected another part");
    require(c.grab(eye,{-.68f,1.05f,0}),"Re-grab partially lowered glass");
    c.drag(-300);
    require(c.travel(Part::LeftGlass)==255,"Lower stop");
    require(!c.cars.panelHit(eye,V(1,-.28f,0),1.25f),"Lowered pane still blocks the opening");
    require(c.grab(eye,{-.71f,.994f,0}),"Reach exposed lip");
    c.drag(280);
    require(!c.travel(Part::LeftGlass),"Raise glass from bottom stop");
    require(c.grab(eye,{-.74f,.79f,.21f}),"Grab driver door");
    c.drag(-210);
    require(c.travel(Part::FrontLeft)==255 && !c.cars.simulating(0),"Opening woke the engine or missed the stop");
    const auto hit=c.cars.panelHit({-1.42f,.77f,.7f},{0,0,-1},1.6f);
    require(hit && hit->part==Part::FrontLeft,"Cannot target open door");
    require(!c.world.contacts({hit->point.x,0,hit->point.z},.15f,1.7f).empty(),"Open door lacks contact");
    require(c.grab({-1.42f,1.42f,.7f},hit->point),"Re-grab open door");
    c.drag(220);
    require(!c.travel(Part::FrontLeft) && c.world.contacts({hit->point.x,0,hit->point.z},.15f,1.7f).empty(),
            "Closed door left a stale contact");
    require(c.grab({0,1.42f,2.95f},{0,.8f,2.f}),"Grab hatch");
    c.drag(200);
    require(c.travel(Part::Trunk)==255,"Hatch did not lift");
    const auto& layout=c.cars.panelLayout(0);
    for (const auto& a:layout.areas) if (a.part==Part::BackRight) {
        const auto window=layout.posed(a,c.cars.panels(0));
        const auto center=window.point(.5f,.5f)+V(0,vehiclePivotHeight,0);
        require(center.y>1.5f && c.world.shootWindow(center+window.normal(),-window.normal(),1.7f,10),
                "Shot missed raised hatch glass");
        require(c.cars.panels(0).brokenPane(Part::BackRight) && !c.cars.panels(0).brokenPane(Part::BackLeft),
                "Raised hatch glass halves coupled");
    }
    for (const auto& a:layout.areas) if (a.part==Part::Trunk) {
        const auto lid=layout.posed(a,c.cars.panels(0));
        const auto center=lid.point(.5f,.5f)+V(0,vehiclePivotHeight,0);
        require(c.grab(center+lid.normal()*.6f,center),"Re-grab raised hatch");
        c.drag(-200);
        require(!c.travel(Part::Trunk) && c.cars.panels(0).brokenPane(Part::BackRight),
                "Closing hatch restored the broken pane");
        break;
    }
}
void shooting(const VehicleConfig& type) {
    Car c(type);
    const auto rotation=glm::angleAxis(1.09f,glm::normalize(V(.1f,1,.02f)));
    c.cars.add({9,1,6},rotation);
    const auto point=[&](V p){return V(9,1,6)+rotation*p;};
    const auto shot=[&](float x,float z) {
        const V origin=point({x,.5f,z});
        const V target=point({x,.5f,.3f});
        require(!c.world.clearShot(origin,target),"Intact glass missing from firearm trace");
        require(c.world.shootWindow(origin,target-origin,1.73f,1,glm::distance(origin,target)),"Missed a half pane");
        require(c.world.clearShot(origin,target),"Broken glass still blocks firearm trace");
    };
    shot(-.25f,-30);
    require(c.cars.panels(1).brokenPane(Part::WindshieldLeft) && !c.cars.panels(1).brokenPane(Part::WindshieldRight),
            "Wrong half of tilted windscreen broke");
    shot(.25f,-5);
    shot(.25f,16);
    require(c.cars.panels(1).brokenPane(Part::BackRight) && !c.cars.panels(1).brokenPane(Part::BackLeft),
            "Wrong half of rear glass broke");
    shot(-.25f,6);
    require(!c.cars.panels(0).changed(),"Editing a second car changed the first");
    const V eye(-1.55f,1.16f,0);
    require(c.grab(eye,{-.6f,1.16f,0}) && c.world.shootWindow(eye,{1,0,0},1.73f,2),"Break held glass");
    c.drag(-90);
    require(!c.hands.grabbing() && !c.travel(Part::LeftGlass) && c.cars.panels(0).brokenPane(Part::LeftGlass),
            "A grip survived destruction of its pane");
    Car blocked(type,true);
    require(!blocked.grab(eye,{-.6f,1.16f,0}) && !blocked.world.shootWindow(eye,{1,0,0},1.73f,3),
            "Wall did not block shot or hand");
    require(blocked.grab({-.9f,1.35f,.2f},{-.72f,.8f,.2f}),"Grab door alongside wall");
    blocked.drag(-250);
    require(blocked.travel(Part::FrontLeft)>0 && blocked.travel(Part::FrontLeft)<50,
            "Door swung through the adjacent wall");
    const V high(0,2.1f,0),aim(.6f,1.17f,0);
    require(!c.grab(high,aim) && !c.world.shootWindow(high,aim-high,1.73f,4),
            "Grab or shot went through the roof to a side window");
}
void strike(const VehicleConfig& type) {
    Car c(type);
    const auto eye=V(-1.5f,1.16f,0);
    MeleeWindows glass(c.world,eye);
    const V blade[]={{0,0,0},{0,.03f,0},{0,0,.04f}};
    const auto sweep=meleeSweep(blade,3,glm::translate(glm::mat4(1),eye),glm::translate(glm::mat4(1),V(0,1.16f,0)));
    MeleeSwingSample swing;
    swing.gripVelocity={.5f,0,0};
    glass.strike(sweep,swing,{},2,1);
    require(!c.cars.panels(0).changed(),"Gentle contact broke glass");
    swing.gripVelocity={8,0,0};
    glass.strike(sweep,swing,{},2,2);
    require(c.cars.panels(0).brokenPane(Part::LeftGlass) && !c.cars.panels(0).brokenPane(Part::RightGlass),
            "Hard swing must shatter only the struck side");
    Car parked(type);
    BoxSpawnMotion motion;
    motion.velocity={10,0,0};
    motion.mass=1;
    motion.continuous=true;
    parked.boxes.add({-1.42f,1.19f,0},V(.10f),motion);
    for (int i=0;i<20;++i) parked.physics->step(1.f/60);
    require(parked.cars.panels(0).brokenPane(Part::LeftGlass) && !parked.cars.simulating(0),
            "Thrown object missed parked glass or activated the car");
}
}
int main(int argc,char** argv) {
    try {
        if (argc!=2) return 1;
        const auto types=loadVehicleConfigs(argv[1]);
        for (const auto& type:types) catalog(type);
        const auto car=std::find_if(types.begin(),types.end(),[](const auto& type){return type.id=="toyota_corolla_1999";});
        require(car!=types.end(),"Missing test vehicle");
        grabAndRelease(*car);
        shooting(*car);
        strike(*car);
        std::cout<<"Vehicle hinges, glass, melee and freehand checks passed\n";
    } catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
