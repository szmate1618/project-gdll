#include "vehicle_layer.hpp"
#include "physics_world.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/constants.hpp>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void panels() {
    const VehicleConfig type;
    const glm::vec3 contacts[] = {{-.6f,0,-1.7f},{.6f,0,-1.7f},{-.8f,0,-.6f},{.8f,0,-.6f},
                                  {-.8f,0,.6f},{.8f,0,.6f},{-.6f,0,1.7f},{.6f,0,1.7f}};
    for (unsigned i = 0; i < 8; ++i) {
        VehicleDamage damage;
        damage.impact(type,contacts[i],2);
        damage.impact(type,contacts[i],14,5);
        require(!damage.bits,"Parking tap or lightweight debris damaged a car");
        for (int j = 0; j < 20; ++j) damage.impact(type,contacts[i],4);
        require(damage.bits == (1u << (2*i)), "Repeated taps stacked or hit the wrong panel");
        damage.impact(type,contacts[i],10);
        damage.impact(type,contacts[i],3);
        require(damage.level(i) == 2, "Weaker impact removed a dent");
        damage.impact(type,contacts[i],16);
        require(damage.level(i) == 3 && !damage.wrecked(), "Offset impact missed the targeted corner");
        damage.impact(type,contacts[i],25);
        require(damage.wrecked(), "High energy hit failed to disable vehicle");
    }
    VehicleDamage soft;
    soft.impact(type,contacts[0],16,75);
    require(soft.level(0) == 1, "Pedestrian received wall damage weighting");
    VehicleDamage nose;
    nose.impact(type,{0,0,-1.8f},15);
    require(nose.level(0)==3 && nose.level(1)==3 && nose.wrecked(),"Central hit missed the second lamp");
    VehicleDamage left;
    left.impact(type,contacts[0],17);
    const auto effects = vehicleDamageEffects(left);
    require(effects.power < 1 && effects.power > 0 && effects.steeringBias < 0 &&
            effects.grip[0] < effects.grip[1] && effects.grip[2] == 1,"Left wheel damage affected wrong axle");
}

void rotatedCrash() {
    auto world = std::make_shared<PhysicsWorld>();
    b3World_SetGravity(world->id(), {0,0,0});
    const auto hull = b3MakeBoxHull(.25f,.46f,.2f);
    auto body = b3DefaultBodyDef();
    // With +90 degrees yaw the front points down world X, left is +Z.
    body.position = {-3.4f,1,.59f};
    const auto wall = b3CreateBody(world->id(),&body);
    auto shape = b3DefaultShapeDef();
    b3CreateHullShape(wall,&shape,&hull.base);
    VehicleLayer cars(world);
    cars.add({0,1,0},glm::half_pi<float>());
    cars.add({18,1,0});
    cars.drive(0,0,0,false);
    cars.setPose(0,cars.pose(0),{-12,0,0});
    for (int i=0; i<15; ++i) world->step(PhysicsWorld::fixedStepSeconds,[&](float dt){cars.beforeStep(dt);});
    const auto damage = cars.pose(0).damage;
    require(damage.bits == 2,"A real rotated Box3D chassis hit should dent only the front left");
    require(!cars.pose(1).damage.bits && !cars.simulating(1),"Distant parked car was affected");
    const auto rev = cars.poseRevision(0);
    cars.damageAt(0,{-.6f,0,-1.8f},8);
    require(cars.poseRevision(0) == rev,"Duplicate damage invalidated the pose");
}

void radiator() {
    auto world = std::make_shared<PhysicsWorld>();
    b3World_SetGravity(world->id(), {0,0,0});
    VehicleLayer cars(world);
    cars.add({0,1,0});
    cars.damageAt(0,{-.6f,0,-1.7f},16);
    const auto original = cars.pose(0).damage.bits;
    cars.drive(0,1,0,false);
    const auto tick = [&](int frames) {
        for (int i=0; i<frames; ++i) world->step(PhysicsWorld::fixedStepSeconds,[&](float dt){cars.beforeStep(dt);});
    };
    tick(44*60);
    require(cars.powertrain(0).rpm > 0,"Damaged engine failed too soon");
    tick(2*60);
    require(cars.powertrain(0).rpm == 0 && cars.pose(0).damage.bits == original,
            "Radiator failure should stop the engine without causing a new dent");
}

void twoCars() {
    auto world = std::make_shared<PhysicsWorld>();
    b3World_SetGravity(world->id(), {0,0,0});
    VehicleLayer cars(world);
    cars.add({0,1,0});
    cars.add({-.3f,1,-5});
    cars.drive(0,0,0,false);
    cars.setPose(0,cars.pose(0),{0,0,-12});
    for (int i=0; i<20; ++i) world->step(PhysicsWorld::fixedStepSeconds,[&](float dt){cars.beforeStep(dt);});
    const auto front = cars.pose(0).damage.bits, rear = cars.pose(1).damage.bits;
    require((front & 15) && (rear & 0xf000) && !(front & 0xf000) && !(rear & 15),
            "A parked car must wake up and receive rear damage from the other car's nose");
}

void parkedWreck() {
    auto world = std::make_shared<PhysicsWorld>();
    auto body = b3DefaultBodyDef();
    body.position = {0,-.5f,0};
    const auto floor = b3CreateBody(world->id(),&body);
    const auto hull = b3MakeBoxHull(20,.5f,20);
    auto shape = b3DefaultShapeDef();
    b3CreateHullShape(floor,&shape,&hull.base);
    VehicleLayer cars(world);
    cars.add({0,.75f,0});
    const auto tick = [&](int frames) {
        for (int i=0; i<frames; ++i) world->step(PhysicsWorld::fixedStepSeconds,[&](float dt){cars.beforeStep(dt);});
    };
    cars.setDriven(0,true);
    tick(90);
    require(!cars.pose(0).damage.bits,"Ordinary suspension contact damaged the car");
    cars.damageAt(0,{-.7f,0,-1.75f},26);
    const auto wreck = cars.pose(0).damage;
    cars.drive(0,1,0,false);
    tick(120);
    require(wreck.wrecked() && glm::length(cars.velocity(0)) < .1f && std::abs(cars.pose(0).chassis.center.z)<.2f,
            "A wreck was able to accelerate");
    cars.setDriven(0,false);
    tick(180);
    require(!cars.simulating(0) && cars.pose(0).damage.bits == wreck.bits, "Parked wreck kept simulating or lost damage");
    auto restored = cars.pose(0);
    restored.damage = {};
    const auto revision = cars.poseRevision(0);
    cars.setPose(0,restored,{});
    require(!cars.pose(0).damage.bits && cars.poseRevision(0)>revision,"Stationary repair did not invalidate the renderer");
}
}
int main() {
    try { panels(); rotatedCrash(); twoCars(); radiator(); parkedWreck(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
