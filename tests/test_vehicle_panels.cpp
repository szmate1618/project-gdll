#include "vehicle_layer.hpp"
#include "vehicle_player.hpp"
#include "vehicle_escape.hpp"
#include "vehicle_collision.hpp"
#include "collision_world.hpp"
#include "interior_fixture.hpp"
#include "melee_windows.hpp"
#include "melee_swing.hpp"
#include "physics_world.hpp"
#include "physics_scene.hpp"
#include "physics_impacts.hpp"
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
        const auto pitch=camera.pitchDegrees();
        hands.look(camera,0,dy);
        require(camera.pitchDegrees()==pitch,"A vehicle panel drag must leave camera pitch fixed");
        for (int i=0;i<30;++i) hands.update(camera,1.f/60,doors,boxes,world,i/60.);
        hands.release(Hand::Left,camera,doors,boxes,world,1);
    }
    unsigned travel(Part p) { return cars.panels(0).travel[partIndex(p)]; }
};
void doorImpact(const VehicleConfig& type) {
    for (float direction : {-1.f,1.f}) for (float side : {-1.f,1.f}) {
        auto model = street(false);
        model.boundsMax.y = 8;
        auto physics = std::make_shared<PhysicsWorld>();
        CollisionWorld world(model,{{{side*1.35f,0,direction*3},.12f,5}});
        PhysicsScene scene(physics,world,model.boundsMin,model.boundsMax);
        VehicleLayer cars(physics,{type});
        world.setVehicles(&cars);
        cars.add({0,.8f,0});
        cars.setDriven(0,true);
        const auto part = side<0 ? Part::FrontLeft : Part::FrontRight;
        // An off-centre contact depends on both mass and rotational inertia.
        const auto response = [&] { return cars.contactInverseMass(0,{1,0,0},{side,1.2f,1.5f}); };
        const float closed = response();
        cars.movePanel(0,part,255);
        require(std::isfinite(closed) && closed>0 && response()==closed,
                "Opening a door changed the chassis response to impact");
        cars.setPose(0,cars.pose(0),{0,0,direction*7});
        for (int i=0;i<60;++i) physics->step(1.f/60,[&](float dt) {
            prepareVehicleScene(cars,scene);
            cars.beforeStep(dt);
        });
        const auto travel = cars.panels(0).travel[partIndex(part)];
        require(direction<0 ? travel<220 : travel==255,"Door impact reacted in the wrong direction");
    }
}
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
        const auto across=a.normal()*.24f;
        for (const float height:{.1f,.5f,.9f}) {
            const auto glass=a.point(.5f,height)+V(0,vehiclePivotHeight,0);
            require(c.world.perceptionLineOfSight(glass-across,glass+across),
                    name+" glass blocked sight at pane "+std::to_string(partIndex(a.part)));
        }
        if (a.part==Part::LeftGlass) {
            const V outside(6,0,0);
            require(c.world.perceptionLineOfSight(center-outside,center+outside),
                    name+" aligned cab windows blocked sight across the vehicle");
        }
        ++panes;
    }
    require(panes>=(name=="ural_4320"?4u:6u),name+" missing cab windows");
    if (name=="japanese_kei_truck_1990s") {
        // The rear sill is 1.17 m above the road. Its lower edge must
        // still hide a crouched player behind the bed through the windshield.
        const auto acrossRear=[&](float y) {
            return c.world.perceptionLineOfSight({.2f,y,0},{.2f,y,-.8f});
        };
        require(acrossRear(1.19f) && !acrossRear(1.15f),"Rear glass leaked sight below the sill");
        const V eyes(.2f,1.65f,-10);
        require(!c.world.perceptionLineOfSight(eyes,{.2f,1,2.2f}) &&
                c.world.perceptionLineOfSight(eyes,{.2f,1.35f,2.2f}),
                "A player behind the truck should be able to duck out of sight");
    }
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
void vehicleCover(const VehicleConfig& type) {
    Car c(type);
    const V left(-2,1.14f,0), right(2,1.14f,0), driver=vehicleSeat(c.cars,0,0);
    require(c.world.perceptionLineOfSight(left,driver) && c.world.perceptionLineOfSight(left,right) &&
            !c.world.clearShot(left,driver),"Seeing the driver through glass must leave the window solid to bullets");
    require(c.world.perceptionLineOfSight({-1.3f,1.65f,0},{-.36f,.79f,0}),
            "The join between the upper and lower hulls hid a lap visible through the window");
    const auto covered=[&](V a,V b) {
        return c.world.perceptionBarrier(a,b)==SightBarrier::vehicle &&
               c.world.perceptionBarrier(b,a)==SightBarrier::vehicle;
    };
    require(covered(driver,driver+V(0,2,0)) && covered({0,2,-1.7f},{0,.5f,-1.7f}),
            "Roof or bonnet failed to block sight");
    require(covered({-2,.75f,0},{2,1.92f,0}) && covered({-2,1.6f,0},{2,.25f,0}) &&
            covered({-2,1.14f,-.57f},{2,1.14f,1.23f}),
            "A near window exposed the far roof, door or pillar");
    c.cars.movePanel(0,Part::LeftGlass,128);
    require(c.cars.breakPane(0,Part::RightGlass) && c.world.perceptionLineOfSight(left,right),
            "Lowered and broken glass must stay transparent");
    const V outside(-1.3f,.75f,0), inside(-.4f,.75f,0);
    require(covered(outside,inside) && c.world.lineOfSight(outside,inside),
            "Closed door must hide the lower body without changing interaction rays");
    c.cars.movePanel(0,Part::FrontLeft,255);
    require(c.world.perceptionLineOfSight(outside,inside) && covered(outside,{2,.75f,0}),
            "Opening the near door should expose only the cabin");
    const auto& layout=c.cars.panelLayout(0);
    for (const auto& a:layout.areas) {
        if (a.hinge!=Part::FrontLeft) continue;
        const auto leaf=layout.posed(a,c.cars.panels(0));
        const auto center=leaf.point(.5f,.5f)+V(0,vehiclePivotHeight,0);
        const auto across=leaf.normal()*.12f;
        if (a.part==Part::LeftGlass)
            require(c.world.perceptionLineOfSight(center-across,center+across),"Open door glass blocked sight");
        if (a.part==Part::FrontLeft && a.base.y<0)
            require(covered(center-across,center+across),"Open door metal lost its cover");
    }
    c.cars.movePanel(0,Part::FrontLeft,0);
    require(covered(outside,inside),"Reclosing the door did not restore cover");
    const auto other=c.cars.add({4,vehiclePivotHeight+.5f,0},glm::radians(25.f));
    const V far(8,1.14f,0);
    require(covered(left,far) && c.world.perceptionLineOfSight(left,right),
            "Sight through two panes must still stop at another car within the segment");
    c.cars.setDriven(other,true);
    auto pose=c.cars.pose(other);
    pose.chassis.center.z+=6;
    for (auto& wheel:pose.wheels) wheel[3].z+=6;
    c.cars.setPose(other,pose,{});
    require(c.world.perceptionLineOfSight(left,far) && !c.cars.simulating(0),
            "Moving a car left stale cover or woke the parked car");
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
    auto pull=input;
    pull.forward=-1;
    for (int i=0;i<80;++i) access.update(dt,c.cars,*place,c.world,player,pull);
    require(!c.travel(part) && !access.climb && place->seat==seat,name+" close from inside");
    access.update(dt,c.cars,*place,c.world,player,{});
    for (int i=0;i<10;++i) access.update(dt,c.cars,*place,c.world,player,input);
    require(!c.travel(part) && !access.climb,name+" a tap opened the door");
    access.update(dt,c.cars,*place,c.world,player,{});
    for (int i=0;i<25;++i) access.update(dt,c.cars,*place,c.world,player,input);
    require(c.travel(part)>0 && !vehicleOpeningClear(c.cars,*place) && !access.climb,
            name+" failed to push the panel before crossing");
    for (int i=0;i<40 && !access.climb;++i) access.update(dt,c.cars,*place,c.world,player,input);
    require(c.travel(part)==255 && access.climb && access.climb->route==VehicleRoute::normal,
            name+" sustained movement did not open the panel and walk out");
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
    VehicleSeatRef driver{0,0};
    toward.yawDegrees=180;
    for (int i=0;i<50;++i) seated.update(.02f,blocked.cars,driver,blocked.world,player,toward);
    require(blocked.travel(Part::FrontLeft)>0 && blocked.travel(Part::FrontLeft)<50,
            "Door pushed from inside swung through the wall");
    blocked.cars.movePanel(0,Part::FrontLeft,255);
    for (int i=0;i<40;++i) seated.update(.02f,blocked.cars,driver,blocked.world,player,toward);
    require(!seated.climb,"Climbed through wall outside door");
    c.cars.movePanel(0,Part::FrontLeft,255);
    // Looking toward the left door, W+D moves past it and W+A moves through it.
    auto diagonal=toward;
    diagonal.yawDegrees=-150;
    diagonal.right=1;
    for (int i=0;i<20;++i) seated.update(.02f,c.cars,driver,c.world,player,diagonal);
    require(!seated.climb,"Looking at the door overrode movement past it");
    diagonal.right=-1;
    for (int i=0;i<20 && !seated.climb;++i) seated.update(.02f,c.cars,driver,c.world,player,diagonal);
    require(seated.climb && seated.climb->exiting,"Diagonal movement through the open door did not start an exit");
    c.world.setBoxes(&c.boxes);
    c.boxes.add(seated.climb->outsideEye-V(0,.95f,0),V(.5f,1.5f,.5f));
    for (int i=0;i<50;++i)
        require(!seated.update(.02f,c.cars,driver,c.world,player,{}),"Occupied landing accepted during exit");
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
    for (int i=0;i<10;++i) step(0,1);
    require(!driver.climbing(),"A tap started a seat transfer");
    for (int i=0;i<10;++i) step(0,-1);
    require(!driver.climbing(),"Seat transfer intent carried over to a door exit");
    for (int i=0;i<85 && driver.occupied();++i) step(0,-1);
    require(!driver.occupied() && rig.walking() && rig.player().grounded(),"Strafing left did not exit the driver seat");
}
void roll(Car& c, int degrees) {
    auto pose = c.cars.pose(0);
    pose.chassis.rotation = glm::angleAxis(glm::radians(float(degrees)),V(0,0,1));
    float height = 0;
    for (const auto& body : c.cars.collision(0).body) {
        const auto* points = b3GetHullPoints(body.hull.get());
        for (int i=0;i<body.hull->vertexCount;++i) {
            const auto p = points[i];
            height = std::max(height,-(pose.chassis.rotation*V(p.x,p.y,p.z)).y);
        }
    }
    pose.chassis.center.y = height+.002f;
    c.cars.setPose(0,pose,{});
}
struct Occupant {
    VehicleAccess access;
    VehicleSeatRef place{};
    FPSController player;
    std::optional<FPSState> step(Car& c, FPSInput input = {}) {
        return access.update(1.f/60,c.cars,place,c.world,player,input);
    }
    FPSInput side(const Car& c,bool across=false) const {
        const auto axis = c.cars.pose(0).chassis.rotation*V(place.seat%2 ? 1 : -1,0,0);
        const auto target = across ? -axis : axis;
        FPSInput input;
        input.forward=1;
        if (std::abs(target.y)>.7f) input.pitchDegrees=target.y>0 ? 75 : -75;
        else input.yawDegrees=target.x>0 ? 0 : 180;
        return input;
    }
    void approach(Car& c,FPSInput input) {
        for (int i=0;i<70 && !access.climb;++i)
            require(!step(c,input),"Dry escape teleported instead of climbing");
    }
    void escape(Car& c) {
        approach(c,side(c));
    }
    void cross(Car& c) {
        const auto input=side(c,true);
        for (int i=0;i<90;++i) step(c,input);
        require(!access.climb && !c.travel(vehicleOpening(c.cars.panelLayout(0),place.seat)),
                "Holding the same direction carried a seat transfer out of the car");
        step(c);
    }
    FPSState finish(Car& c,const std::string& name) {
        require(access.climb && access.climb->emergency(),name+" did not start");
        auto last = access.eye(c.cars,place);
        for (int i=0;i<100;++i) {
            const auto pose = vehicleTraversalPose(c.cars,place,*access.climb);
            require(pose.vault && glm::length(pose.vault->crossingVector())>.1f &&
                std::isfinite(pose.bodyYawDegrees),name+" missing traversal animation");
            if (const auto exit=step(c)) {
                player.restoreMovement(*exit);
                require(exit->grounded && !exit->water.swimming && glm::distance(last,player.eyePosition())<.1f,
                        name+" failed to settle outside");
                return *exit;
            }
            require(bool(access.climb),name+" interrupted");
            const auto eye = access.eye(c.cars,place);
            require(glm::distance(eye,last)<.15f,name+" discontinuous climb");
            last=eye;
        }
        throw std::runtime_error(name+" never completed");
    }
};
void emergencies(const VehicleConfig& type) {
    Car c(type,true);
    Occupant occupant;
    occupant.escape(c);
    require(!occupant.access.climb,"Walked through a closed door");
    auto& access = occupant.access;
    auto& place = occupant.place;
    const auto roof = c.cars.panelHit(vehicleSeat(c.cars,0,0),{0,1,0},2);
    require(roof && roof->part == Part::None && roof->distance > .05f,"Roof did not block a shot from inside");
    require(!access.punchWindow(c.cars,place,c.world,{1,0,0}),"Punched a window across the cabin");
    require(access.punchWindow(c.cars,place,c.world,{-1,0,0}),"Seated punch missed side window");
    require(!access.toggleDriving(c.cars,place) && !c.cars.panels(0).brokenPane(Part::LeftGlass),
            "Strike allowed driving or broke glass before contact");
    for (int i=0;i<35;++i) occupant.step(c);
    require(c.cars.panels(0).brokenPane(Part::LeftGlass) && !c.cars.panels(0).brokenPane(Part::RightGlass),
            "Impact did not isolate the struck pane");
    require(!c.cars.breakPane(0,Part::LeftGlass),"Repeated strike broke one pane twice");
    const auto sounds = c.physics->impacts().take();
    require(sounds.size()==1 && sounds.front().sound.material==AcousticMaterial::glass && sounds.front().sound.shatter &&
            sounds.front().sound.position.x<0 && c.physics->impacts().takeNoises().size()==1,
            "Missing or duplicate glass impact");
    occupant.escape(c);
    require(!access.climb,"Broken glass bypassed a wall");
    occupant.cross(c);
    require(place.seat==1 && !access.driving,"Blocked driver could not cross to the passenger seat");
    require(c.world.shootWindow(vehicleSeat(c.cars,0,1),{1,0,0},1.73f,1) &&
            c.cars.panels(0).brokenPane(Part::RightGlass),"Shot from inside failed");
    c.cars.setPose(0,c.cars.pose(0),{0,0,2});
    occupant.escape(c);
    require(!access.climb,"Escaped a moving car on dry land");
    c.cars.setPose(0,c.cars.pose(0),{});
    occupant.escape(c);
    require(access.climb && access.climb->route==VehicleRoute::sideWindow,"Broken passenger window unavailable");
    c.world.setBoxes(&c.boxes);
    c.boxes.add(access.climb->outsideEye-V(0,.5f,0),V(.5f,.9f,.5f));
    for (int i=0;i<100;++i) require(!occupant.step(c),"Escaped onto a newly blocked landing");
    require(!access.climb && place.seat==1,"Interrupted escape lost the seat");
    c.world.setBoxes(nullptr);
    occupant.escape(c);
    require(occupant.finish(c,"Passenger window").feet.x>1,"Wrong side after passenger exit");

    Car front(type);
    Occupant driver;
    require(front.cars.breakPane(0,Part::WindshieldLeft),"Windshield fixture");
    FPSInput ahead;
    ahead.forward=1;
    driver.approach(front,ahead);
    require(driver.finish(front,"Windshield").feet.z<-.9f,"Did not crawl onto the hood");

    Car rear(type);
    Occupant passenger;
    passenger.place.seat=3;
    require(rear.cars.breakPane(0,Part::BackRight),"Rear glass fixture");
    ahead.forward=-1;
    passenger.approach(rear,ahead);
    require(passenger.finish(rear,"Rear glass").feet.z>.9f,"Did not crawl onto the rear deck");

    Car pinned(type);
    pinned.cars.add({-1.74f,vehiclePivotHeight,0});
    pinned.cars.breakPane(0,Part::LeftGlass);
    Occupant trapped;
    trapped.escape(pinned);
    require(!trapped.access.climb,"Climbed through the car parked alongside");

    Car swinging(type);
    Occupant striker;
    require(striker.access.punchWindow(swinging.cars,striker.place,swinging.world,{-1,0,0}),"Punch fixture");
    swinging.cars.movePanel(0,Part::FrontLeft,255);
    for (int i=0;i<35;++i) striker.step(swinging);
    require(!swinging.cars.panels(0).brokenPane(Part::LeftGlass),"Punched a pane after it swung out of reach");
}
void uprightWindow(const VehicleConfig& type,std::size_t seat) {
    Car c(type);
    Occupant person;
    person.place.seat=seat;
    const auto pane=Part(partIndex(Part::LeftGlass)+seat);
    const auto name=type.id+" side window "+std::to_string(seat);
    require(c.cars.breakPane(0,pane),name+" missing");
    person.escape(c);
    const auto exit=person.finish(c,name);
    require((seat%2 ? 1 : -1)*exit.feet.x>1 && exit.feet.y<.1f,name+" landed on wrong side");
}
void chooseOpening(const VehicleConfig& type) {
    Car c(type);
    c.cars.movePanel(0,Part::FrontLeft,255);
    c.cars.breakPane(0,Part::WindshieldLeft);
    Occupant driver;
    FPSInput ahead;
    ahead.forward=1;
    FPSInput left;
    left.right=-1;
    FPSInput chord;
    chord.crouch=chord.jump=true;
    for (int i=0;i<20;++i) driver.step(c,chord);
    require(!driver.access.climb,"Stationary keys selected a dry exit");
    for (int i=0;i<9;++i) driver.step(c,left);
    for (int i=0;i<9;++i) driver.step(c,ahead);
    require(!driver.access.climb,"Door intent carried over to the windshield");
    driver.approach(c,ahead);
    require(driver.access.climb && driver.access.climb->route==VehicleRoute::endWindow,
            "An open door took priority over moving through the windshield");

    Car blocked(type,true);
    blocked.cars.breakPane(0,Part::LeftGlass);
    blocked.cars.breakPane(0,Part::WindshieldLeft);
    Occupant pinned;
    pinned.approach(blocked,left);
    require(!pinned.access.climb,"A blocked side exit silently redirected through the windshield");

    Car ajar(type);
    ajar.cars.movePanel(0,Part::FrontLeft,80);
    ajar.cars.breakPane(0,Part::LeftGlass);
    Occupant escaping;
    escaping.approach(ajar,left);
    require(!ajar.travel(Part::FrontLeft) && escaping.access.climb &&
            escaping.access.climb->route==VehicleRoute::sideWindow,"Failed to line up a broken window");
    require(escaping.finish(ajar,"Ajar door").feet.x<-1,"Exited through the wrong side");
}
void rollover(const VehicleConfig& type,int degrees,bool door) {
    Car c(type);
    roll(c,degrees);
    Occupant person;
    const auto name = type.id+" rolled "+std::to_string(degrees)+(door ? " door" : " window");
    if (degrees>0 && degrees<135) {
        c.cars.breakPane(0,Part::LeftGlass);
        person.escape(c);
        require(!person.access.climb,name+" escaped down through the road");
        person.cross(c);
        require(person.place.seat==1,name+" could not climb across to upper side");
    }
    if (!door) {
        const auto pane=person.place.seat ? Part::RightGlass : Part::LeftGlass;
        const auto& areas=c.cars.panelLayout(0).areas;
        const auto& glass=*std::find_if(areas.begin(),areas.end(),[&](const auto& a){return a.part==pane;});
        const auto box=c.cars.pose(0).chassis;
        const auto aim=box.center+box.rotation*glass.point(.5f,.5f)-person.access.eye(c.cars,person.place);
        require(person.access.punchWindow(c.cars,person.place,c.world,aim),name+" could not strike glass");
        for (int i=0;i<35;++i) person.step(c);
        require(c.cars.panels(0).brokenPane(pane),name+" strike missed");
    }
    person.escape(c);
    if (door) require(vehicleOpeningClear(c.cars,person.place),name+" could not push open");
    const auto exit=person.finish(c,name);
    if (degrees>=135) require(exit.feet.x>1 && exit.feet.y<.1f,name+" failed to crawl outside");
    else require(exit.feet.y>1,name+" failed to pull up on top");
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
void horns(const std::vector<VehicleConfig>& types) {
    VehicleLayer cars(std::make_shared<PhysicsWorld>(), types);
    float lowest = 2, highest = 0;
    for (std::size_t i = 0; i < types.size(); ++i) {
        const auto center = V(float(i) * 8, .68f, 0);
        const auto id = cars.add(center, 0, i);
        const auto noise = cars.pressHorn(id);
        const auto sound = cars.hornMix(center).front();
        require(noise && sound.gain > 0 && noise->position == sound.position && sound.position.z < 0,
                "Horn must originate near the grille for both players and AI");
        require(!cars.pressHorn(id), "Held horn emitted a new AI noise every tick");
        if (types[i].id == "ural_4320") require(sound.type == HornType::ural, "Missing Ural air horn");
        else if (types[i].id == "japanese_kei_truck_1990s") require(sound.type == HornType::kei, "Missing kei horn");
        else {
            require(sound.type == HornType::car, "Ordinary car did not share the car recording");
            lowest = std::min(lowest, sound.pitch);
            highest = std::max(highest, sound.pitch);
        }
        cars.beforeStep(.2f);
        require(!cars.hornOn(id), "Released horn did not clear");
    }
    require(highest - lowest > .1f, "Passenger cars lost their distinct tuning");
    for (std::size_t i = 0; i < 6; ++i) cars.pressHorn(i);
    const auto mix = cars.hornMix({});
    require(mix.front().car == 0 && mix.back().car == 3 && !cars.hornMix(V(-100,0,0))[0].gain,
            "Horn selection lost nearest cars or ignored distance");
    cars.resetParked(0, cars.pose(0));
    require(!cars.hornOn(0), "Reset left a car honking");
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
        horns(types);
        for (const auto& type:types) {
            catalog(type);
            for (std::size_t i=0;i<type.seats.size();++i) {
                walkThrough(type,i);
                uprightWindow(type,i);
            }
            if (!type.cabin) walkThrough(type,vehicleTrunk);
        }
        const auto car=std::find_if(types.begin(),types.end(),[](const auto& type){return type.id=="toyota_corolla_1999";});
        require(car!=types.end(),"Missing test vehicle");
        vehicleCover(*car);
        doorImpact(*car);
        intent(*car);
        driverControls(*car);
        emergencies(*car);
        chooseOpening(*car);
        for (const auto& type:types) for (int degrees : {-90,90,180})
            for (bool door : {false,true}) rollover(type,degrees,door);
        for (int degrees : {-82,98,172,188}) rollover(*car,degrees,false);
        grabAndRelease(*car);
        shooting(*car);
        strike(*car);
        std::cout<<"Vehicle hinges, glass, melee and freehand checks passed\n";
    } catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
