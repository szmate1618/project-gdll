#include "vehicle_layer.hpp"
#include "vehicle_player.hpp"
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
void walkThrough(const VehicleConfig& type, std::size_t seat) {
    Car c(type);
    const auto& layout=c.cars.panelLayout(0);
    const auto part=vehicleOpening(layout,seat);
    const auto& hinge=layout.hinges[partIndex(part)];
    const bool trunk=part==Part::Trunk;
    const auto& leaf=*std::find_if(layout.areas.begin(),layout.areas.end(),[&](const auto& a){return a.part==part;});
    const V outward=trunk ? V(0,0,-hinge.axis.x) : V(hinge.axis.y,0,0);
    auto start=leaf.point(trunk?.5f:.68f,1)+outward*1.35f;
    start.y=1.7f;
    const auto name=type.id+" "+std::to_string(seat);
    c.cars.movePanel(0,part,255);
    FPSController player;
    require(player.spawn(start,c.world),name+" approach spawn");
    VehicleAccess access;
    FPSInput input;
    input.yawDegrees=glm::degrees(std::atan2(-outward.z,-outward.x));
    input.forward=1;
    input.crouch=!trunk && partIndex(part)!=seat;
    constexpr float dt=1.f/60;
    std::optional<VehicleSeatRef> place;
    for (int i=0;i<100 && !place;++i) {
        place=access.board(dt,c.cars,c.world,player,input);
        if (!place) player.update(dt,input,c.world);
    }
    require(place && place->seat==seat,name+" walk-in failed at "+std::to_string(player.feet().x)+","+std::to_string(player.feet().z));
    require(!access.toggleDriving(c.cars,*place) && access.climb &&
            glm::distance(access.eye(c.cars,*place),player.eyePosition())<.01f,name+" entry snapped or took controls");
    for (int i=0;i<60;++i)
        require(!access.update(dt,c.cars,*place,c.world,player,{}),name+" aborted");
    require(!access.climb && !access.driving && !c.cars.simulating(0) &&
            glm::distance(access.eye(c.cars,*place),vehicleSeat(c.cars,0,seat))<.01f,name+" failed to settle");
    require((access.stance(c.cars,*place)!=PlayerStance::Standing)==trunk,name+" cargo posture");
    input.crouch=false;
    input.yawDegrees=glm::degrees(std::atan2(outward.z,outward.x));
    if (seat==0) {
        require(access.toggleDriving(c.cars,*place) && access.driving && c.cars.simulating(0),name+" drive");
        for (int i=0;i<30;++i) access.update(dt,c.cars,*place,c.world,player,input);
        require(!access.climb && access.toggleDriving(c.cars,*place) && !access.driving,name+" stop driving in seat");
        access.update(dt,c.cars,*place,c.world,player,{});
    } else require(!access.toggleDriving(c.cars,*place),name+" passenger took controls");
    FPSInput handle=input;
    handle.crouch=true;
    handle.forward=-1;
    for (int i=0;i<50;++i) access.update(dt,c.cars,*place,c.world,player,handle);
    require(!c.travel(part),name+" close from inside");
    for (int i=0;i<25;++i) access.update(dt,c.cars,*place,c.world,player,input);
    require(!access.climb,name+" exited through closed panel");
    handle.forward=1;
    for (int i=0;i<50;++i) access.update(dt,c.cars,*place,c.world,player,handle);
    require(c.travel(part)==255,name+" open from inside");
    std::optional<FPSState> exit;
    for (int i=0;i<90 && !exit;++i) exit=access.update(dt,c.cars,*place,c.world,player,input);
    require(exit && exit->grounded && glm::dot(exit->feet-leaf.base,outward)>.3f,name+" exit failed");
}
void intent(const VehicleConfig& type) {
    Car c(type);
    FPSController player;
    require(player.spawn({-1.25f,1.7f,.15f},c.world),"Intent fixture failed to spawn");
    FPSInput toward;
    toward.yawDegrees=0;
    toward.forward=1;
    auto past=toward;
    past.yawDegrees=90;
    VehicleAccess access;
    const auto declined=[&](FPSInput input,int frames,VehicleAvailability available={}) {
        for (int i=0;i<frames;++i) require(!access.board(1.f/60,c.cars,c.world,player,input,available),
                                         "Unintended boarding");
    };
    declined(toward,30);
    c.cars.movePanel(0,Part::FrontLeft,90);
    declined(toward,30);
    c.cars.movePanel(0,Part::FrontLeft,255);
    declined(past,45);
    declined(toward,10);
    declined({},1);
    declined(toward,10);
    declined(toward,30,[](auto,auto){return false;});
    c.cars.setPose(0,c.cars.pose(0),{0,0,2});
    declined(toward,35);
    c.cars.setPose(0,c.cars.pose(0),{});
    auto strafe=past;
    strafe.forward=0; strafe.right=-1;
    std::optional<VehicleSeatRef> seat;
    for (int i=0;i<16 && !seat;++i) seat=access.board(1.f/60,c.cars,c.world,player,strafe);
    require(seat && seat->seat==0,"Deliberate strafe into open door ignored");
    c.cars.movePanel(0,Part::FrontLeft,0);
    require(access.update(.02f,c.cars,*seat,c.world,player,{}).has_value(),"Door shut at takeoff failed to cancel");
    Car blocked(type,true);
    VehicleAccess seated;
    toward.yawDegrees=180;
    toward.crouch=true;
    for (int i=0;i<50;++i) seated.update(.02f,blocked.cars,{0,0},blocked.world,player,toward);
    require(blocked.travel(Part::FrontLeft)>0 && blocked.travel(Part::FrontLeft)<50,
            "Door pushed from inside swung through the wall");
    blocked.cars.movePanel(0,Part::FrontLeft,255);
    toward.crouch=false;
    for (int i=0;i<40;++i) seated.update(.02f,blocked.cars,{0,0},blocked.world,player,toward);
    require(!seated.climb,"Climbed through wall outside door");
    c.cars.movePanel(0,Part::FrontLeft,255);
    // Looking toward the left door, W+D moves past it and W+A moves through it.
    auto diagonal=toward;
    diagonal.yawDegrees=-150;
    diagonal.right=1;
    for (int i=0;i<20;++i) seated.update(.02f,c.cars,{0,0},c.world,player,diagonal);
    require(!seated.climb,"Looking at the door overrode movement past it");
    diagonal.right=-1;
    for (int i=0;i<20 && !seated.climb;++i) seated.update(.02f,c.cars,{0,0},c.world,player,diagonal);
    require(seated.climb && seated.climb->exiting,"Diagonal movement through the open door did not start an exit");
    c.world.setBoxes(&c.boxes);
    c.boxes.add(seated.climb->outsideEye-V(0,.95f,0),V(.5f,1.5f,.5f));
    for (int i=0;i<50;++i)
        require(!seated.update(.02f,c.cars,{0,0},c.world,player,{}),"Occupied landing accepted during exit");
    require(!seated.climb && glm::distance(seated.eye(c.cars,{0,0}),vehicleSeat(c.cars,0,0))<.001f,
            "Interrupted exit lost its seat");
}
void driverControls(const VehicleConfig& type) {
    Car c(type);
    const auto rotation=glm::angleAxis(.7f,V(0,1,0));
    auto pose=c.cars.pose(0);
    pose.chassis.rotation=rotation;
    for (auto& wheel : pose.wheels) wheel=glm::mat4_cast(rotation)*wheel;
    c.cars.setPose(0,pose,{});
    c.cars.movePanel(0,Part::FrontLeft,255);
    CameraRig rig(c.world,c.model.boundsMin,c.model.boundsMax,1.5f);
    require(rig.enterWalking(rotation*V(-1.6f,1.7f,.19f)),"Driver spawn");
    VehiclePlayer driver;
    require(!driver.toggleDriving(c.cars),"Enter boarded while on foot");
    rig.camera().setOrientation(-glm::degrees(.7f),0);
    const auto step=[&](float forward,float right=0) {
        FPSInput input;
        input.forward=forward;
        input.right=right;
        input.yawDegrees=rig.camera().yawDegrees();
        driver.move(1.f/60,input,c.cars,rig,c.world);
        if (driver.occupied()) driver.updateCamera(c.cars,rig.camera(),c.world);
        else rig.update(1.f/60,forward,right,0,false,false);
    };
    for (int i=0;i<110;++i) {
        const auto eye=rig.camera().position();
        step(1);
        require(glm::distance(eye,rig.camera().position())<.15f,"Camera jumped during entry");
    }
    require(driver.occupied() && !driver.driving() && !driver.climbing() &&
            glm::dot(rig.camera().direction(),rotation*V(0,0,-1))>.99f,"Walking failed to face forwards in driver seat");
    require(driver.toggleDriving(c.cars) && driver.driving(),"Enter did not start driving");
    rig.camera().setOrientation(180-glm::degrees(.7f),0);
    for (int i=0;i<20;++i) step(1);
    require(driver.toggleDriving(c.cars) && !driver.driving() && driver.occupied(),"Enter ejected driver");
    for (int i=0;i<20;++i) step(1);
    require(!driver.climbing(),"Throttle carried into exit");
    step(0);
    rig.camera().setOrientation(-90-glm::degrees(.7f),0);
    for (int i=0;i<20;++i) step(0,1);
    require(!driver.climbing(),"Strafing away from the driver's door started an exit");
    for (int i=0;i<85 && driver.occupied();++i) step(0,-1);
    require(!driver.occupied() && rig.walking() && rig.player().grounded(),"Strafing left did not exit the driver seat");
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
    require(c.grab(eye,{-.789f,.962f,0}),"Reach exposed lip");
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
    require(blocked.grab({-.9f,1.35f,.2f},{-.8f,.8f,.2f}),"Grab door alongside wall");
    const auto held=blocked.hands.grabbedPanel();
    require(held && held->second==Part::FrontLeft,"Grabbed glass instead of the door alongside wall");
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
        for (const auto& type:types) {
            catalog(type);
            for (std::size_t i=0;i<type.seats.size();++i) walkThrough(type,i);
            if (!type.cabin) walkThrough(type,vehicleTrunk);
        }
        const auto car=std::find_if(types.begin(),types.end(),[](const auto& type){return type.id=="toyota_corolla_1999";});
        require(car!=types.end(),"Missing test vehicle");
        intent(*car);
        driverControls(*car);
        grabAndRelease(*car);
        shooting(*car);
        strike(*car);
        std::cout<<"Vehicle hinges, glass, melee and freehand checks passed\n";
    } catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
