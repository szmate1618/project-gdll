#include "fps_controller.hpp"
#include "interior_fixture.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"
#include "vehicle_collision.hpp"
#include "vehicle_physics.hpp"
#include "vehicle_player.hpp"
#include "vehicle_suspension.hpp"
#include <box3d/box3d.h>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
using glm::vec3;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Model road(bool lowBeam) {
    Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model, {-80,0,-80}, {-80,0,80}, {80,0,80}, {80,0,-80}, "terrain");
    if (lowBeam)
        interior_fixture::quad(model, {-4,1.8f,-.5f}, {4,1.8f,-.5f}, {4,4,-.5f}, {-4,4,-.5f},
                               "building_walls", glm::mat4(1), true);
    interior_fixture::bounds(model);
    model.boundsMax.y = 10;
    return model;
}

struct Fixture {
    Model model;
    std::shared_ptr<PhysicsWorld> physics = std::make_shared<PhysicsWorld>();
    VehicleLayer cars;
    CollisionWorld world;
    PhysicsScene scene{physics,world,model.boundsMin,model.boundsMax};
    BoxLayer boxes{physics};
    explicit Fixture(const VehicleConfig& type, bool lowBeam=false, std::vector<TrunkCollider> trunks={})
        : model(road(lowBeam)), cars(physics,{type}), world(model,trunks) {
        world.setVehicles(&cars);
        cars.add({0,vehiclePivotHeight,0});
    }
    void tick(int frames) {
        for (int i=0; i<frames; ++i) physics->step(1.f/60,[&](float dt) {
            cars.beforeStep(dt);
            prepareVehicleScene(cars,scene);
            scene.prepare(boxes);
        });
    }
    void moveReplica(vec3 velocity, float dt) {
        auto pose = cars.pose(0);
        pose.chassis.center += velocity*dt;
        for (auto& wheel : pose.wheels) wheel[3] += glm::vec4(velocity*dt,0);
        cars.setPose(0,pose,velocity);
    }
    bool blocked(vec3 feet, float height) const {
        std::vector<Contact> hits;
        cars.appendContacts(feet,.3f,height,0,hits);
        return !hits.empty();
    }
    bool intersects(vec3 center) const {
        std::vector<Contact> hits;
        cars.appendContacts(CollisionBox{center,vec3(.04f)},0,hits);
        return !hits.empty();
    }
};

void reverseIntoTree(const VehicleConfig& type) {
    for (float lateral : {0.f,.55f}) {
        Fixture f(type,false,{{{lateral,0,12},.12f,7}});
        f.cars.setDriven(0,true);
        f.tick(120);
        f.cars.drive(0,-1,0,false);
        float closest = 100;
        for (int i=0;i<720;++i) {
            f.tick(1);
            const auto body = f.cars.pose(0).chassis;
            const auto trunk = glm::conjugate(body.rotation)*(vec3(lateral,body.center.y,12)-body.center);
            closest = std::min(closest,trunk.z-type.dimensions.z*.5f);
            if (closest < .15f && f.cars.velocity(0).z < 1.f) break;
        }
        if (closest < .04f || closest > .2f)
            throw std::runtime_error(type.id+" unexpected rear clearance "+std::to_string(closest));
    }
}

void fleet(const VehicleConfig& type) {
    Fixture f(type);
    const float z = type.cabin ? type.cabin->center.z : 0;
    const auto roof = f.cars.groundAt(0,z,0,5);
    require(roof && roof->normal.y > .99f && roof->height > 1.25f, "Missing flat roof");
    if (type.cabin)
        require(std::abs(roof->height - vehiclePivotHeight - type.cabin->center.y - type.cabin->halfExtents.y) < .003f,
                "Cab roof height disagrees with the cab fit");
    else {
        const auto hood = f.cars.groundAt(0,-type.dimensions.z*.42f,0,5);
        require(hood && hood->height < roof->height-.3f, "Hood was filled to roof height");
    }
    for (bool driven : {false,true}) {
        if (driven) f.cars.setDriven(0,true);
        const auto top = f.cars.groundAt(0,z,0,5);
        require(top && std::abs(top->height-roof->height) < .001f, "Roof shifted on activation");
        for (float a : {-.48f,-.2f,0.f,.2f,.48f})
            require(!f.intersects({0,.06f,a*type.dimensions.z}), "Small box obstructed underneath");
        require(f.intersects(type.wheels[0]+vec3(0,vehiclePivotHeight,0)), "Missing front tire contact");
        // Check the full sidewall below the body, even on a beveled tire.
        const auto& hub = type.wheels[0];
        const float outside = hub.x - type.tireWidth*.5f;
        require(f.intersects({outside-.02f,.10f,hub.z}) && !f.intersects({outside-.06f,.10f,hub.z}),
                "Front tire sidewall missed its fitted width");
        require(f.blocked({0,roof->height-.05f,z},1.8f) && !f.blocked({0,roof->height+.003f,z},1.8f),
                "Walking and ground queries disagree on the roof");
    }
}

void payload(const VehicleConfig& type, float height, float z) {
    Fixture f(type);
    const bool covered = type.id=="ural_4320";
    const auto deck = f.cars.groundAt(0,z,height-.05f,height+.05f);
    require(deck && std::abs(deck->height-height)<.002f, "Wrong deck height");
    if (covered) {
        const auto canvas = f.cars.groundAt(0,z,0,4);
        require(canvas && std::abs(canvas->height-3.005f)<.002f && f.blocked({0,1.422f,z},1.8f) &&
                !f.blocked({0,1.422f,z},1.1f), "Cargo cover must leave crouch clearance only");
        require(f.intersects({0,2.1f,3.63f}) && !f.intersects({0,2.6f,3.63f}), "Rear loading opening was lost");
        require(f.intersects({0,2.85f,3.58f}) && f.intersects({1,2.65f,3.58f}) &&
                !f.intersects({0,2.85f,2.5f}), "Rear curtain must stop at the entrance");
        require(f.intersects({.61f,2.2f,-.596f}), "Missing spare tire behind the cab");
        for (float axle : {1.089f,2.489f})
            require(f.intersects({1,.4f,axle}), "Missing parked tandem wheel");
    }
    const auto box = f.boxes.add({0,height+.36f,z},vec3(.16f));
    f.tick(90);
    require(std::abs(f.boxes.pose(box).center.y-height-.08f)<.01f, "Prop fell through the parked vehicle");
    f.cars.setDriven(0,true);
    f.tick(90);
    const auto floor = f.cars.groundAt(0,z,height-.3f,height+.3f);
    require(floor && std::abs(f.boxes.pose(box).center.y-floor->height-.08f)<.02f,
            "Physical support changed on activation");
}

void rider(const VehicleConfig& type, float height, float z, bool crouch) {
    Fixture f(type);
    FPSController player;
    auto state = player.movementState();
    state.feet = {0,height+.1f,z};
    state.stance = crouch ? PlayerStance::Crouched : PlayerStance::Standing;
    state.posture = crouch ? 1.f : 0.f;
    player.restoreMovement(state);
    FPSInput input;
    input.crouch = crouch;
    player.update(.4f,input,f.world);
    require(player.grounded() && std::abs(player.feet().y-height-.002f)<.003f, "Player missed the top surface");
    const auto start = player.feet();
    const auto initial = f.cars.pose(0);
    const auto p = initial.chassis.center;
    const auto localMass = vehicleChassisCenterOfMass(type);
    const auto dt = player.config().fixedDt;
    // Accelerate and turn within the available grip, including on the rear
    // of the long truck where the point velocity differs most from the cab.
    float previous = 0;
    auto mass = p + localMass;
    for (int i = 1; i <= 180; ++i) {
        const float fraction = glm::smoothstep(0.f, 180.f, float(i));
        const auto q = glm::angleAxis(.18f*fraction, vec3(0,1,0));
        auto pose = initial;
        pose.chassis.rotation = q;
        pose.chassis.center += fraction * vec3(.2f,0,-.65f);
        for (auto& wheel : pose.wheels)
            wheel = glm::translate(glm::mat4(1),pose.chassis.center)*glm::mat4_cast(q)*glm::translate(glm::mat4(1),-p)*wheel;
        const auto nextMass = pose.chassis.center + q * localMass;
        f.cars.setPose(0,pose,(nextMass-mass)/dt,{0,.18f*(fraction-previous)/dt,0});
        player.update(dt,input,f.world);
        require(player.grounded() && glm::distance(player.feet(),pose.chassis.center+q*(start-p))<.004f,
                "Gentle acceleration and turning left the rider behind");
        require(player.noises().empty(), "Passive travel produced footsteps");
        mass = nextMass;
        previous = fraction;
    }
    if (crouch) {
        input.crouch = false;
        player.update(.5f,input,f.world);
        require(player.grounded() && player.stance()==PlayerStance::Crouched &&
                player.feet().y+player.bodyHeight()<=2.926f, "Player stood through the canvas");
    }
}

void underneath(const VehicleConfig& type) {
    Fixture f(type);
    BoxSpawnMotion motion;
    motion.velocity = {0,0,6};
    motion.friction = 0;
    motion.linearDamping = 0;
    const auto box = f.boxes.add({0,.055f,-3},vec3(.1f),motion);
    f.tick(60);
    require(f.boxes.pose(box).center.z>2.5f && f.boxes.pose(box).center.y>.04f, "Loose object could not slide under the car");
}

void replicaTires(const VehicleConfig& type) {
    Fixture f(type);
    auto pose = f.cars.pose(0);
    // At hub height the body overlaps the tire, so probe the bottom edge.
    const auto p = type.wheels[0];
    const vec3 bottom{p.x,.06f,p.z};
    require(f.intersects(bottom), "Replica is missing its neutral tire");
    pose.wheels[0][3].y += .14f;
    f.cars.setPose(0,pose,{});
    require(!f.intersects(bottom), "Replica tire ignored suspension compression");
    pose.wheels[0][3].y -= .14f;
    f.cars.setPose(0,pose,{});
    const auto edge = bottom+vec3(0,0,.25f);
    require(f.intersects(edge), "Straight replica tire missed the edge of its contact shape");
    pose.wheels[0] = glm::translate(glm::mat4(1),vec3(pose.wheels[0][3])) *
        glm::rotate(glm::mat4(1),.7f,vec3(0,1,0)) * glm::mat4(glm::mat3(pose.wheels[0]));
    f.cars.setPose(0,pose,{});
    require(f.intersects(bottom) && !f.intersects(edge),
            "Replica steering left a straight tire behind");
    const auto count = b3World_GetCounters(f.physics->id());
    require(count.bodyCount==1 && count.jointCount==0, "Replica created local wheel bodies");
}

void tandemMass(const VehicleConfig& type) {
    PhysicsWorld world;
    VehicleCollision fit(type);
    VehiclePhysics truck(world,type,fit,{0,vehiclePivotHeight,0},glm::quat(1,0,0,0));
    truck.activate();
    float mass = b3Body_GetMass(truck.body);
    for (auto wheel : truck.wheels) mass += b3Body_GetMass(wheel);
    for (auto carrier : truck.bogies) mass += b3Body_GetMass(carrier);
    const auto spinInertia = [&](int i) { return b3Body_GetMassData(truck.wheels[i]).inertia.cy.y; };
    std::cout << "Truck mass=" << mass << " front inertia=" << spinInertia(0)
              << " tandem inertia=" << spinInertia(2)+spinInertia(4) << '\n';
    require(std::abs(mass-type.weightKg)<.01f, "Tandem carriers changed the truck mass");
    for (int i : {0,1})
        require(std::abs(spinInertia(i)-spinInertia(i+2)-spinInertia(i+4))<.001f,
                "Tandem tires changed the spin inertia per suspension point");
}

void tandemTires(const VehicleConfig& type) {
    Fixture f(type);
    const auto check = [&] {
        const auto pose = f.cars.pose(0);
        for (int i : {2,3}) {
            const auto center = vec3(pose.wheels[i][3]);
            const auto offset = pose.chassis.rotation * vec3(0,0,.7f);
            require(f.intersects(center-offset) && f.intersects(center+offset),
                    "Rear tires missed a tandem axle");
            require(!f.intersects(center), "Invisible wheel between the tandem axles");
        }
    };
    check();
    f.cars.setDriven(0,true);
    check();
    f.tick(120);
    require(f.cars.groundedWheels(0)==6, "All six tires should touch a level road");
    f.cars.drive(0,.65f,.2f,false);
    for (int i=0; i<20; ++i) {
        f.tick(10);
        check();
    }
    require(glm::length(f.cars.velocity(0))>2, "Tandem contact test never accelerated");
    f.cars.setDriven(0,false);
    f.tick(480);
    require(!f.cars.simulating(0) && b3World_GetCounters(f.physics->id()).jointCount==0,
            "Settled truck retained its running gear");
    check();
    f.cars.setDriven(0,true);
    f.tick(60);
    check();
    require(f.cars.groundedWheels(0)==6, "Reactivating the truck lost a tire");
}

constexpr float golfRoof = 1.397f; // Flat support area under the curved 1.410 m roof.
void onGolfRoof(Fixture& f, FPSController& player, glm::vec2 speed = {}) {
    player.teleport({0,golfRoof+.01f,.3f});
    player.update(16*player.config().fixedDt,{},f.world);
    auto state = player.movementState();
    require(state.grounded && std::abs(state.feet.y-golfRoof) < .01f, "Player missed the Golf roof");
    if (speed == glm::vec2(0)) return;
    // Start the rider and the car already cruising together.
    f.cars.setPose(0,f.cars.pose(0),{speed.x,0,speed.y});
    state.horizontalVelocity = state.vehicleCarry = speed;
    player.restoreMovement(state);
}

void walkOnRoof(const VehicleConfig& type) {
    Fixture f(type);
    FPSController player, pedestrian;
    onGolfRoof(f,player,{0,-10});
    pedestrian.teleport({5,.002f,.3f});
    const float dt = player.config().fixedDt;
    pedestrian.update(16*dt,{},f.world);
    FPSInput input;
    input.run = true;
    input.forward = 1;
    for (int i = 0; i < 30; ++i) {
        f.moveReplica({0,0,-10},dt);
        player.update(dt,input,f.world);
        pedestrian.update(dt,input,f.world);
    }
    const auto state = player.movementState();
    require(state.grounded && state.vaultRunUp == 0 && pedestrian.feet().z < .1f &&
            std::abs(player.feet().z - f.cars.pose(0).chassis.center.z - pedestrian.feet().z) < .001f &&
            std::abs(player.solvedVelocity().z + 10 - pedestrian.solvedVelocity().z) < .001f,
            "The car's speed changed walking acceleration or counted as a running start");
}

void brakingSlide(const VehicleConfig& type) {
    Fixture f(type);
    FPSController player;
    onGolfRoof(f,player);
    const auto start = player.feet();
    const float dt = player.config().fixedDt;
    const auto drive = [&](float speed) {
        f.moveReplica({0,0,-speed},dt);
        player.update(dt,{},f.world);
        require(player.grounded() && player.noises().empty(), "Riding or sliding counted as walking");
    };
    // A gentle start followed by a steady cruise at 90 km/h.
    for (int i = 1; i <= 600; ++i) drive(25.f*i/600);
    for (int i = 0; i < 60; ++i) drive(25);
    require(std::abs(player.feet().z - f.cars.pose(0).chassis.center.z - start.z) < .003f &&
            std::abs(player.solvedVelocity().z + 25) < .002f,
            "The player failed to reach cruising speed under gentle acceleration");
    // Brake at 10 m/s² for 300 ms. The rider should slide a short way
    // towards the windscreen, between full traction and a frictionless coast.
    for (int i = 1; i <= 36; ++i) drive(25 - 10*i*dt);
    const auto sliding = player.movementState();
    const float forward = f.cars.pose(0).chassis.center.z + start.z - sliding.feet.z;
    require(forward > .12f && forward < .25f && sliding.horizontalVelocity.y < -23 &&
            sliding.horizontalVelocity.y > -24 && std::abs(player.solvedVelocity().z - sliding.horizontalVelocity.y) < .003f,
            "Hard braking should transfer some speed while allowing the rider to slide");
    FPSInput input;
    input.jump = true;
    input.swingMovementScale = 0;
    player.update(12*dt,input,f.world);
    require(!player.grounded() && player.movementState().horizontalVelocity == sliding.horizontalVelocity,
            "Jumping mid-slide replaced the rider's speed with the car's speed");
}

void slideOffRoof(const VehicleConfig& type) {
    Fixture f(type);
    FPSController player;
    onGolfRoof(f,player,{6,0});
    f.cars.setPose(0,f.cars.pose(0),{});
    // The car is stopped abruptly. Even without jump input the rider
    // should travel over the side and keep the remaining speed in flight.
    const auto dt = player.config().fixedDt;
    for (int i = 0; i < 60 && player.grounded(); ++i) player.update(dt,{},f.world);
    const auto leaving = player.movementState();
    require(!leaving.grounded && leaving.horizontalVelocity.x > 4 && leaving.horizontalVelocity.x < 6,
            "A hard stop failed to throw the sliding rider off the roof");
    player.update(20*dt,{},f.world);
    require(!player.grounded() && player.movementState().horizontalVelocity == leaving.horizontalVelocity &&
            std::abs(player.solvedVelocity().x-leaving.horizontalVelocity.x) < .001f,
            "The rider lost momentum going over the edge without jumping");
}

void jumpFromRoof(const VehicleConfig& type) {
    Fixture f(type);
    FPSController player;
    onGolfRoof(f,player,{0,-25}); // 90 km/h
    const auto start = player.feet();
    FPSInput input;
    input.jump = true;
    player.update(1.f/120,input,f.world);
    require(!player.grounded() && std::abs(player.feet().z-start.z+25.f/120)<.0001f &&
            player.movementState().horizontalVelocity == glm::vec2(0,-25),
            "A stationary rider lost the car's 90 km/h on the first step of a jump");

    // Neither braking the car nor starting a heavy swing should brake the jump.
    f.cars.setPose(0,f.cars.pose(0),{});
    FPSController replay;
    replay.restoreMovement(player.movementState());
    input.swingMovementScale = 0;
    input.yawDegrees = 45;
    for (auto* rider : {&player,&replay}) {
        rider->update(32 * player.config().fixedDt,input,f.world);
        require(!rider->grounded() && std::abs(rider->feet().z-start.z+6.875f)<.001f &&
                rider->movementState().horizontalVelocity == glm::vec2(0,-25),
                "A swing or replay changed the rider's airborne momentum");
    }
    player.update(1.f,input,f.world);
    const auto landing = player.movementState();
    require(landing.grounded && landing.feet.y < .01f && landing.vehicleCarry == landing.horizontalVelocity &&
            landing.horizontalVelocity.y < -15 && landing.horizontalVelocity.y > -25,
            "Road landing should let normal ground braking slow the incoming momentum");
    player.update(1.f,{},f.world);
    player.update(.5f,{},f.world);
    require(glm::length(player.movementState().horizontalVelocity) < .001f, "Rider kept sliding on the road");
}

void jumpFromTurningRoof(const VehicleConfig& type) {
    Fixture f(type);
    f.cars.setDriven(0,true);
    FPSController player;
    onGolfRoof(f,player);
    f.cars.applyImpulse(0,{.5f*type.weightKg,0,0},{0,vehiclePivotHeight,1.5f});
    // Let friction bring the rider up to the speed of the turning roof.
    player.update(.32f,{},f.world);
    const auto atFeet = f.cars.pointVelocity(0,player.feet());
    require(glm::distance(player.movementState().vehicleCarry,glm::vec2(atFeet.x,atFeet.z)) < .02f,
            "A turning car failed to transfer tangential velocity at the rider's feet");
    auto state = player.movementState();
    state.horizontalVelocity.x += 3;
    player.restoreMovement(state);
    require(glm::distance(atFeet,f.cars.velocity(0)) > .1f, "Fixture must turn at the rider's feet");
    const float dt = player.config().fixedDt;
    FPSInput input;
    input.forward = 1;
    input.yawDegrees = 0;
    input.jump = true;
    player.update(dt,input,f.world);
    require(!player.grounded() && glm::distance(player.solvedVelocity(),
            vec3(state.horizontalVelocity.x,atFeet.y+player.config().jumpVelocity-player.config().gravity*dt,
                 state.horizontalVelocity.y)) < .001f,
            "A jump lost the rider's walking or turning speed after correction");
}

void landBackOnRoof(const VehicleConfig& type) {
    Fixture f(type);
    FPSController player;
    onGolfRoof(f,player,{0,-25});
    const float dt = 1.f/60;
    for (int tick = 0; tick <= 60; ++tick) {
        f.moveReplica({0,0,-25},dt);
        FPSInput input;
        input.jump = tick == 0 || tick == 60;
        player.update(dt,input,f.world);
        require(std::abs(player.solvedVelocity().z+25) < .001f,
                "Landing or jumping again lost or doubled the platform speed");
        if (tick == 59)
            require(player.grounded() && std::abs(player.feet().y-golfRoof) < .01f,
                    "A straight jump missed the coasting car");
        if (input.jump) require(!player.grounded(), "Rider failed to take off");
    }
}

void blockedRider(const VehicleConfig& type) {
    Fixture f(type,true);
    FPSController player;
    onGolfRoof(f,player,{0,-28});
    f.moveReplica({0,0,-28},.05f);
    player.update(.05f,{},f.world);
    require(player.feet().z >= -.201f && player.feet().z < -.19f &&
            std::abs(player.movementState().horizontalVelocity.y) < .01f,
            "Fast rider should reach and stop at the low beam");

    Fixture jumping(type,true);
    onGolfRoof(jumping,player,{2,-25});
    FPSInput input;
    input.jump = true;
    player.update(.12f,input,jumping.world);
    require(!player.grounded() && player.feet().z >= -.201f &&
            glm::distance(player.movementState().horizontalVelocity, glm::vec2(2,0)) < .01f,
            "A beam must stop airborne travel through it while allowing motion along it");
}

void bonnet(const VehicleConfig& type) {
    Fixture f(type);
    const auto start = vec3(0,.002f,-.5f*type.dimensions.z-.6f);
    FPSController player;
    player.teleport(start);
    player.update(.05f,{},f.world);
    const FPSInput jump{1,0,90,false,true};
    player.update(.02f,jump,f.world);
    const auto path = player.movementState().vault;
    require(path && path->surface == PlayerVault::Surface::vehicle,"Jump missed parked bonnet");
    player.update(1,{},f.world);
    player.update(.7f,{},f.world);
    require(player.grounded() && player.feet().y > .55f && player.feet().y < 1.1f,"Missed bonnet landing");
    player.teleport(start);
    player.update(.05f,{},f.world);
    f.cars.setPose(0,f.cars.pose(0),{0,0,5});
    player.update(.02f,jump,f.world);
    require(!player.movementState().vault,"Grabbed a passing car");
}

void coveredBoarding(const VehicleConfig& type) {
    Fixture f(type);
    FPSController player;
    player.teleport({0,.002f,4.1f});
    FPSInput input;
    input.crouch = true;
    player.update(.4f,input,f.world);
    for (bool entering : {true,false}) {
        input.yawDegrees = entering ? -90.f : 90.f;
        input.forward = 1;
        if (!entering) player.update(.65f,input,f.world);
        input.jump = true;
        player.update(1.f/60,input,f.world);
        const auto path = player.movementState().vault;
        require(path && path->style()==PlayerVault::Style::tailgate, "Crouched jump missed the tailgate");
        input.jump = false;
        input.forward = 0;
        player.update(1.f,input,f.world);
        const auto box = player.collisionBox();
        require(box && std::abs(box->halfExtents.x - .30f) < .0001f,
                "Tailgate crossing must keep the 60 cm box");
        FPSController prediction;
        prediction.restoreMovement(player.movementState());
        for (auto* controller : {&player,&prediction}) {
            controller->update(1.f,input,f.world);
            controller->update(.4f,input,f.world);
            require(controller->grounded() && controller->stance()==PlayerStance::Crouched &&
                    std::abs(controller->feet().y-(entering ? 1.422f : .002f)) < .005f,
                    "Crouched crossing failed to finish on the supported side of the gate");
        }
    }
    // A crate on the destination must prevent the pull-through.
    f.world.setBoxes(&f.boxes);
    f.boxes.add({0,1.82f,2.53f},vec3(.8f));
    player.teleport({0,.002f,4.1f});
    input.yawDegrees = -90;
    player.update(.4f,input,f.world);
    input.forward = 1;
    input.jump = true;
    player.update(1.f/60,input,f.world);
    require(!player.movementState().vault, "Boarding ignored cargo in the landing space");
}

void openBedBoarding(const VehicleConfig& type) {
    Fixture f(type);
    const auto board = [&](vec3 feet,float yaw) {
        FPSController player;
        player.teleport(feet);
        player.update(.1f,{},f.world);
        player.update(1.f/60,{1,0,yaw,false,true},f.world);
        return player;
    };
    for (float yaw : {-90.f,0.f,180.f}) {
        auto player = board({yaw<0 ? 0.f : yaw==0 ? -1.3f : 1.3f,.002f,yaw<0 ? 2.2f : .7f},yaw);
        const auto path = player.movementState().vault;
        require(path && path->style()==PlayerVault::Style::twoHand,"Could not vault into the open truck bed");
        FPSController replay;
        replay.restoreMovement(player.movementState());
        for (int i=0;i<90;++i) {
            player.update(1.f/60,{},f.world);
            replay.update(1.f/60,{},f.world);
        }
        require(player.grounded() && std::abs(player.feet().y-.651f)<.005f && player.feet()==replay.feet(),
                "Boarding must land on the open deck after replay");
    }
    f.world.setBoxes(&f.boxes);
    f.boxes.add({0,1.05f,1.f},vec3(.8f));
    require(!board({0,.002f,2.2f},-90).movementState().vault,"Boarding ignored cargo");
}
void selectiveCabin(const VehicleConfig& type) {
    Fixture f(type);
    auto& cars=f.cars;
    const auto other=cars.add({10,vehiclePivotHeight,0},glm::radians(45.f));
    const auto fitted=[&](std::size_t car) {
        const auto center=cars.pose(car).chassis.center;
        auto filter=b3DefaultQueryFilter();
        filter.maskBits=vehicleCabinCategory;
        bool found=false;
        b3World_OverlapAABB(f.physics->id(),{{center.x-3,-1,-3},{center.x+3,4,3}},filter,
            [](b3ShapeId,void* context) {
                *static_cast<bool*>(context)=true;
                return false;
            },&found);
        return found;
    };
    require(!fitted(0) && !fitted(other),"An empty truck started with interior contacts");
    cars.setCabinOccupied(0,true);
    require(fitted(0) && !fitted(other) && !cars.simulating(0),"Cabin contacts woke a parked truck or its neighbours");
    const auto count=b3World_GetCounters(f.physics->id()).shapeCount;
    cars.setCabinOccupied(0,true);
    require(b3World_GetCounters(f.physics->id()).shapeCount==count,"A second occupant duplicated the cabin");
    const auto stake=cars.cabinDrop(0,0,{.06f,.04f,1.5f});
    require(stake && stake->center.z>0 && stake->center.y>.65f,"Long gear was forced through the cab wall");
    cars.setCabinOccupied(0,false);
    require(!fitted(0),"Empty cab retained contacts after the last exit");

    // Load loose items without a player. A corner of the world-aligned cab
    // bounds lies outside the rotated door, and the deck is already hollow.
    const auto saved=cars.pose(other);
    const auto& frame=saved.chassis;
    const auto point=[&](vec3 local){return frame.center+frame.rotation*local;};
    f.boxes.add(point({0,.12f,.8f}),vec3(.1f));
    f.boxes.add(point({.82f,.25f,-1}),vec3(.1f));
    cars.resetParked(other,saved);
    require(!fitted(other),"Bed cargo or a box outside a tilted door enabled the cab");
    const auto road=point({0,-.62f,-.92f});
    const auto under=f.boxes.add(road,vec3(.06f));
    const auto buried=f.boxes.add(point({-.58f,-.425f,-1.09f}),{.03f,.30f,.05f});
    cars.resetParked(other,saved,&f.boxes);
    const auto recovered=glm::inverse(frame.rotation)*(f.boxes.pose(buried).center-frame.center);
    require(fitted(other) && recovered.y>-.13f && recovered.z<-.5f && f.boxes.pose(under).center==road,
            "Legacy gear recovery missed a buried item or moved an item on the road");
    f.boxes.remove(buried);
    cars.resetParked(other,saved,&f.boxes);
    require(!fitted(other),"An item beneath the truck kept its cabin active");
    const auto item=f.boxes.add(point({.285f,.15f,-.79f}),vec3(.10f));
    cars.resetParked(other,saved);
    require(fitted(other) && !cars.simulating(other),"Saved item did not enable the parked cab");
    f.tick(120);
    const auto rest=glm::inverse(frame.rotation)*(f.boxes.pose(item).center-frame.center);
    require(fitted(other) && std::abs(rest.y)<.04f && std::abs(rest.z+.79f)<.1f,
            "Sleeping item lost the passenger seat");
    cars.setDriven(other,true);
    f.tick(2);
    require(fitted(other),"Starting the truck discarded its contents");
    cars.setDriven(other,false);
    f.boxes.remove(item);
    f.tick(60);
    require(!fitted(other),"An emptied cabin never reverted to simple collision");
}

void openBedRide(const VehicleConfig& type) {
    Fixture f(type);
    FPSController player;
    player.teleport({-.24f,.002f,2.1f});
    FPSInput input;
    player.update(.1f,input,f.world);
    input.jump = true;
    player.update(.05f,input,f.world);
    input.jump = false;
    input.forward = 1;
    input.crouch = true;
    player.update(.7f,input,f.world);
    input.forward = 0;
    input.crouch = false;
    player.update(.6f,input,f.world);
    require(player.grounded() && std::abs(player.feet().y-.651f)<.005f, "Jump over the kei tailboard failed");
    const auto cargo = f.boxes.add({.27f,.82f,.35f},vec3(.18f));
    f.world.setBoxes(&f.boxes);
    f.tick(60);
    const auto start = player.feet();
    f.cars.drive(0,.35f,0,false);
    for (int i=0; i<180; ++i) {
        f.tick(1);
        player.update(1.f/60,input,f.world);
    }
    const auto pose = f.cars.pose(0).chassis;
    const auto rider = glm::conjugate(pose.rotation)*(player.feet()-pose.center);
    const auto crate = glm::conjugate(pose.rotation)*(f.boxes.pose(cargo).center-pose.center);
    require(pose.center.z < -2 && player.grounded() &&
            glm::distance(rider,start-vec3(0,vehiclePivotHeight,0)) < .03f, "Rider slid off the accelerating kei");
    require(std::abs(crate.x) < .6f && crate.z < 1.54f && std::abs(crate.y+vehiclePivotHeight-.739f) < .02f,
            "Moving cargo did not stay on the deck");
}
}

int main() {
    try {
        const auto types = viewer::loadVehicleConfigs(TEST_VEHICLE_CONFIGS);
        for (const auto& type : types) {
            std::cout << type.id << '\n';
            fleet(type);
            reverseIntoTree(type);
            if (type.id=="ural_4320") {
                tandemMass(type);
                tandemTires(type);
                payload(type,1.420f,1.3f);
                rider(type,1.420f,1.3f,true);
                rider(type,1.420f,3.26f,true); // Tight against a moving rear board.
                rider(type,3.005f,1.3f,false);
                coveredBoarding(type);
            } else if (type.id=="japanese_kei_truck_1990s") {
                selectiveCabin(type);
                payload(type,.649f,.6f);
                rider(type,.649f,.6f,false);
                openBedBoarding(type);
                openBedRide(type);
            } else if (type.id=="volkswagen_golf_mk1_1983") {
                replicaTires(type);
                underneath(type);
                walkOnRoof(type);
                brakingSlide(type);
                slideOffRoof(type);
                jumpFromRoof(type);
                jumpFromTurningRoof(type);
                landBackOnRoof(type);
                blockedRider(type);
                bonnet(type);
                payload(type,golfRoof,.3f);
                rider(type,golfRoof,.3f,false);
            }
        }
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
