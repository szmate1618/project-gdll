#include "context_action.hpp"
#include "physics_world.hpp"
#include "player_interaction.hpp"
#include "vehicle_player.hpp"
#include "window_fixture.hpp"
#include "window_layer.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
using V = glm::vec3;
using Part = VehiclePart;
constexpr float dt = PhysicsWorld::fixedStepSeconds;
void require(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}

struct House {
    Model model = window_fixture::house();
    std::shared_ptr<PhysicsWorld> physics = std::make_shared<PhysicsWorld>();
    DoorLayer doors{prepareDoorPanels(model),physics};
    BoxLayer boxes{physics};
    CollisionWorld world{model,{},&doors};
    ContextAction action;
    PlayerInteraction hands;
    Camera camera;
    House() {
        world.enableWindows(model);
        world.setBoxes(&boxes);
        world.windows()->setObservers({{{2,1.5f,7}}});
    }
    void aim(V eye, V point) {
        camera.setPosition(eye);
        camera = camera.aimed(point-eye);
    }
    void press(int frames=125, const ContextAction::Blocked& blocked={}) {
        for (int i=0;i<frames;++i) {
            action.update(dt,i==0,camera,doors,world,hands,false,{},false,blocked);
            physics->step(dt);
        }
    }
};

void doors() {
    House h;
    const auto& panel = h.doors.panel(0);
    h.aim(panel.center+2.f*panel.outward,panel.center);
    h.press();
    require(h.doors.angle(0)==0,"Door operated from outside reach");
    h.aim(panel.center-panel.outward,panel.center);
    PlayerInteraction other;
    require(other.press(Hand::Left,h.camera,h.doors,h.boxes,h.world,0),"Door grip fixture");
    h.press(60,[&](const auto& action) { return action.conflicts(other,{}); });
    require(h.doors.angle(0)==0,"Took a grabbed door");
    other.cancel();
    require(h.hands.press(Hand::Left,h.camera,h.doors,h.boxes,h.world,0),"Own door grip fixture");
    h.press(10);
    require(!h.hands.grabbing(),"Enter did not take over own drag");
    require(h.doors.angle(0)>0 && h.doors.angle(0)<.5f,"Door must swing gradually on its hinge");
    for (int i=0;i<115;++i) {
        h.action.update(dt,false,h.camera,h.doors,h.world,h.hands,false);
        h.physics->step(dt);
    }
    require(h.doors.angle(0)>1.48f && h.doors.angle(0)<1.65f,"Door did not open");
    const auto open = h.doors.pointState(0,{}).point;
    h.aim(open+V(1,0,0),open);
    h.press();
    require(std::abs(h.doors.angle(0))<.025f,"Aiming at open leaf did not close the door");

    auto inward = panel;
    inward.inward = true;
    inward.center += V(0,0,5);
    inward.hinge += V(0,0,5);
    const auto id = h.doors.reserveRuntimeDoors(1);
    h.doors.installRuntimeDoor(id,inward);
    h.aim(inward.center+inward.outward,inward.center);
    h.press();
    require(h.doors.angle(id)<-1.48f,"Inward runtime door opened the wrong way");
    h.doors.evictRuntimeDoor(id);

    House wall;
    auto obstruction = wall.model;
    interior_fixture::quad(obstruction,{-1,0,6.45f},{1,0,6.45f},{1,2.4f,6.45f},{-1,2.4f,6.45f},"barrier");
    wall.world = CollisionWorld(obstruction,{},&wall.doors);
    wall.aim({0,1.5f,7},{0,1.5f,6});
    wall.press();
    require(wall.doors.angle(1)==0,"Operated through an opaque wall");
    wall.aim({0,1.5f,5},{0,1.5f,6});
    wall.press();
    require(wall.doors.angle(1)>.1f && wall.doors.angle(1)<.48f,
            "Expected wall to arrest swing, angle "+std::to_string(wall.doors.angle(1)));
}

void windows() {
    House h;
    auto& w = *h.world.windows();
    const auto center = w.leaf(4).center;
    h.aim(center+V(0,0,1),center);
    h.press();
    require(!w.state(4).angle,"Exterior unlatched closed window");
    h.aim(center-V(0,0,1),center);
    PlayerInteraction other;
    require(other.press(Hand::Left,h.camera,h.doors,h.boxes,h.world,0) && other.grabbedWindow()==4,
            "Window grip fixture");
    h.press(60,[&](const auto& action) { return action.conflicts(other,{}); });
    require(!w.state(4).angle,"Enter moved another player's gripped sash");
    other.cancel();
    h.press();
    require(w.state(4).angle==9000 && !w.state(5).angle,"Inside did not open just the selected leaf");
    h.aim(w.leaf(4).center+V(.6f,0,0),w.leaf(4).center);
    h.press();
    require(!w.state(4).angle,"Failed to shut window");
    w.setAngle(4,20);
    h.aim(center+V(0,0,.65f),w.leaf(4).center);
    h.press();
    require(w.state(4).angle==9000,"Exterior could not finish opening an ajar sash");
    w.setAngle(4,60);
    h.aim(center+V(0,0,.65f),w.leaf(4).center);
    h.press();
    require(!w.state(4).angle,"Exterior could not close a wide-open sash");
    h.boxes.add({2.27f,1.5f,5.72f},{.16f,.2f,.15f});
    h.aim(center+V(.38f,0,-1),center);
    h.press(1);
    for (int i=0;i<60;++i) h.action.update(dt,false,h.camera,h.doors,h.world,h.hands,false);
    require(w.state(4).angle>0 && w.state(4).angle<4500,"Window swung through a box");
}

Model road() {
    Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model,{-20,0,-20},{-20,0,20},{20,0,20},{20,0,-20},"terrain");
    interior_fixture::bounds(model);
    return model;
}
struct Car {
    Model model = road();
    std::shared_ptr<PhysicsWorld> physics = std::make_shared<PhysicsWorld>();
    DoorLayer doors{{},physics};
    CollisionWorld world{model};
    VehicleLayer cars;
    VehiclePlayer player;
    CameraRig rig{world,model.boundsMin,model.boundsMax,1.5f};
    ContextAction action;
    PlayerInteraction hands;
    explicit Car(const VehicleConfig& type):cars(physics,{type}) {
        world.setVehicles(&cars);
        cars.add({2,vehiclePivotHeight,3},.35f);
    }
    V point(Part part,float u,float v) const {
        const auto& layout = cars.panelLayout(0);
        const auto& a = *std::find_if(layout.areas.begin(),layout.areas.end(),[&](const auto& a){return a.part==part;});
        const auto box = cars.pose(0).chassis;
        return box.center+box.rotation*a.point(u,v);
    }
    unsigned travel(Part part) const { return cars.panels(0).travel[partIndex(part)]; }
    void aim(V point) {
        auto& camera = rig.camera();
        camera = camera.aimed(point-camera.position());
    }
    void press(bool rear=false,int frames=165) {
        for (int i=0;i<frames;++i) {
            auto& camera = rig.camera();
            std::optional<VehicleSeatRef> place;
            if (player.occupied()) place = {*player.car(),player.seat()};
            action.update(dt,i==0,camera,doors,world,hands,rear,place,player.driving());
            FPSInput input;
            input.yawDegrees = camera.yawDegrees();
            input.pitchDegrees = camera.pitchDegrees();
            player.move(dt,input,cars,rig,world,&action.vehicle);
            if (player.occupied()) player.updateCamera(cars,camera,world);
            else rig.update(dt,action.vehicle.walk.x,action.vehicle.walk.y,0,false,false);
        }
    }
};

void roundTrip(const VehicleConfig& type, std::size_t seat, float distance) {
    Car c(type);
    const auto& layout = c.cars.panelLayout(0);
    const auto part = vehicleOpening(layout,seat);
    const bool trunk = part == Part::Trunk;
    const auto& h = layout.hinges.at(partIndex(part));
    const auto box = c.cars.pose(0).chassis;
    const auto outward = box.rotation*(trunk ? V(0,0,-h.axis.x) : V(h.axis.y,0,0));
    const float u = trunk ? .5f : .68f;
    const auto target = c.point(part,u,.75f);
    auto eye = c.point(part,u,1) + outward*distance;
    eye.y = 1.7f;
    const auto name = type.id+" seat "+std::to_string(seat)+" at "+std::to_string(distance)+" m";
    require(c.rig.enterWalking(eye),name+" spawn");
    c.aim(target);
    require(!ContextAction::prompt(c.rig.camera(),c.doors,c.world,false).empty(),name+" missing boarding prompt");
    c.press(!trunk && partIndex(part)!=seat);
    require(c.player.occupied() && c.player.seat()==seat && !c.player.driving() && !c.player.climbing(),
            name+" failed to climb in, travel "+std::to_string(c.travel(part)));
    require(c.travel(part)==(trunk ? 255u : 0u),name+" wrong door or trunk state after entry");
    if (!trunk) {
        const auto pane = Part(partIndex(Part::LeftGlass)+seat);
        const auto glass = c.point(pane,.5f,.65f);
        if (!seat) {
            c.press();
            require(c.player.driving(),name+" failed to start driving when facing forward");
            c.aim(glass);
            c.press();
            require(!c.player.driving() && !c.travel(pane) && !c.travel(part),name+" driving did not take priority");
        }
        c.aim(glass);
        c.press();
        require(c.travel(pane)==255 && !c.travel(part) && !c.player.driving(),name+" failed to lower window");
        c.press();
        require(!c.travel(pane) && !c.travel(part) && !c.player.driving(),name+" failed to raise window through empty aperture");
        if (distance < 1.f) {
            c.cars.breakPane(0,pane);
            c.press();
            require(!c.travel(pane) && !c.travel(part) && !c.player.driving(),name+" broken glass activated a control");
        }
        c.aim(target);
    } else if (distance >= 1.f) c.cars.movePanel(0,part,0);
    c.press();
    require(!c.player.occupied() && c.rig.walking() && !c.travel(part),name+" failed to exit and close");
}

void blockedExit(const VehicleConfig& type) {
    Car c(type);
    const auto box = c.cars.pose(0).chassis;
    const auto outward = box.rotation*V(-1,0,0);
    const auto door = c.point(Part::FrontLeft,.68f,.75f);
    auto eye = door+outward;
    eye.y = 1.7f;
    require(c.rig.enterWalking(eye),"Blocked exit fixture spawn");
    c.aim(door);
    c.press();
    require(c.player.occupied() && !c.travel(Part::FrontLeft),"Blocked exit fixture entry");
    c.cars.add(box.center+outward*2.1f,box.rotation);
    c.aim(door);
    c.press();
    require(c.player.occupied() && !c.player.climbing() && c.travel(Part::FrontLeft)>0 &&
            !vehicleOpeningClear(c.cars,{0,0}),"A neighboring car failed to stop the door and exit");
}
} // namespace

int main(int argc,char** argv) {
    try {
        if (argc!=2) return 1;
        doors();
        windows();
        for (const auto& type : loadVehicleConfigs(argv[1])) {
            if (type.id=="toyota_corolla_1999") blockedExit(type);
            for (float distance : {1.1f,.65f}) {
                for (std::size_t i=0;i<type.seats.size();++i) roundTrip(type,i,distance);
                if (!type.cabin) roundTrip(type,vehicleTrunk,distance);
            }
        }
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
