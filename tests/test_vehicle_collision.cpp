#include "fps_controller.hpp"
#include "interior_fixture.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"
#include "vehicle_collision.hpp"
#include "vehicle_physics.hpp"
#include "vehicle_player.hpp"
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
    auto pose = f.cars.pose(0);
    const auto p = pose.chassis.center;
    const auto q = glm::angleAxis(.18f,vec3(0,1,0));
    pose.chassis.rotation = q;
    pose.chassis.center += vec3(.2f,0,-.65f);
    for (auto& wheel : pose.wheels)
        wheel = glm::translate(glm::mat4(1),pose.chassis.center)*glm::mat4_cast(q)*glm::translate(glm::mat4(1),-p)*wheel;
    f.cars.setPose(0,pose,{0,0,-19.5f});
    player.update(1.f/30,input,f.world);
    require(player.grounded() && glm::distance(player.feet(),pose.chassis.center+q*(start-p))<.004f,
            "Turning vehicle left its rider behind");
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
void blockedRider(const VehicleConfig& type) {
    Fixture f(type,true);
    FPSController player;
    player.teleport({0,golfRoof+.01f,.3f});
    player.update(.15f,{},f.world);
    require(player.grounded(), "Player missed the Golf roof before the low beam");
    auto pose = f.cars.pose(0);
    pose.chassis.center.z -= 1.4f;
    for (auto& wheel : pose.wheels) wheel[3].z -= 1.4f;
    f.cars.setPose(0,pose,{0,0,-28});
    player.update(.05f,{},f.world);
    require(player.feet().z >= -.201f, "Fast car carried its rider through a low beam");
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
                payload(type,.649f,.6f);
                rider(type,.649f,.6f,false);
                openBedBoarding(type);
                openBedRide(type);
            } else if (type.id=="volkswagen_golf_mk1_1983") {
                replicaTires(type);
                underneath(type);
                blockedRider(type);
                bonnet(type);
                payload(type,golfRoof,.3f);
                rider(type,golfRoof,.3f,false);
            }
        }
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
