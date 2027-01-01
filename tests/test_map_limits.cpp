#include "box_layer.hpp"
#include "collision_box.hpp"
#include "collision_world.hpp"
#include "fps_controller.hpp"
#include "grenades.hpp"
#include "physics_grab.hpp"
#include "physics_scene.hpp"
#include "physics_world.hpp"
#include "vehicle_layer.hpp"
#include "zombie_movement.hpp"

#include <box3d/box3d.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using namespace viewer;
constexpr float tick = PhysicsWorld::fixedStepSeconds;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// Translated, reflected ground covering [11,35] x [-16,2]. Neither the
// unused vertex nor the longer road should extend its playable footprint.
Model ground() {
    Model model;
    Primitive quad;
    for (auto v : {glm::vec3(-1,0,-1), {-1,0,1}, {1,0,1}, {1,0,-1}, {80,0,80}})
        quad.vertices.push_back({v});
    quad.indices = {0,1,2,0,2,3};
    model.primitives.push_back(quad);
    auto placement = glm::translate(glm::mat4(1), glm::vec3(23,0,-7));
    model.draws.push_back({0,glm::scale(placement,glm::vec3(-12,1,9)),"terrain"});
    model.draws.push_back({0,glm::scale(placement,glm::vec3(40,1,.2f)),"roads_test"});
    model.boundsMin = {-17,0,-16};
    model.boundsMax = {63,0,2};
    return model;
}

void characters() {
    auto model = ground();
    CollisionWorld world(model);
    world.encloseMap();
    require(world.mapLimits() && world.mapLimits()->contains({34.9f,0,-15.9f}) &&
            !world.mapLimits()->contains({35.1f,0,-7}), "Wrong transformed terrain extent");
    require(!world.groundAt(35.1f,-4,-1,1), "Walls must never extend walkable ground");
    const auto corner = world.contacts({11,200,2}, .3f, 1.8f);
    require(corner.size()==2 && corner[0].normal+corner[1].normal==glm::vec3(1,0,-1),
            "High corner must return both inward normals");
    const auto prone = world.contacts(CollisionBox{{34.5f,-20,0},{.2f,.15f,1},
        glm::angleAxis(glm::radians(70.f),glm::vec3(0,1,0))});
    require(prone.size()==1 && prone.front().normal.x==-1 && prone.front().depth>.4f,
            "Rotated prone box crossed the wall below the terrain");
    ContactCandidates cache;
    require(world.simpleTravelerClear({29,0,-9},{30,0,-9},.3f,1.8f,cache) &&
            !world.simpleTravelerClear({34,0,-9},{34.9f,0,-9},.3f,1.8f,cache),
            "Distant movement must respect wall clearance");
    auto feet = glm::vec3(34,0,-9);
    for (int i=0; i<35; ++i)
        feet = moveZombieBody(feet, feet+glm::vec3(.1f,0,-.05f),world,nullptr,0,nullptr,&cache).feet;
    require(feet.x>34.5f && feet.x<34.71f && feet.z<-10.4f, "Zombie failed to slide along the wall");

    FPSController player;
    require(player.spawn({12.5f,2,-14.5f},world), "Player spawn failed");
    FPSInput input;
    input.forward=1; input.run=true; input.yawDegrees=-135;
    for (int i=0; i<120; ++i) {
        input.jump = i==8;
        player.update(tick,input,world);
        const auto p=player.feet();
        require(p.x>=11.29f && p.z>=-15.71f && p.y>-.01f, "Player escaped through the corner");
    }
    require(player.grounded() && player.feet().x<11.5f && player.feet().z<-15.5f,
            "Player must reach the corner and land on the terrain");
}

void physics() {
    const auto model = ground();
    CollisionWorld world(model);
    world.encloseMap();
    auto simulation = std::make_shared<PhysicsWorld>();
    {
        PhysicsScene scene(simulation,world,model.boundsMin,model.boundsMax);
        scene.prewarmGround({23,0,-7});
        BoxLayer boxes(simulation);
        const auto id = boxes.add({40,1,5},{.6f,.4f,.8f});
        const auto inside = [&] {
            const auto pose = boxes.pose(id);
            return pose.center.x<=34.71f && pose.center.z<=1.61f && pose.center.y>0;
        };
        require(inside(), "A drop ahead of the player started over the edge");
        {
            PhysicsGrab grab(boxes.prop(id),{},100,true);
            grab.setTarget({39,2,4});
            require(inside(), "Crafting bypassed the map wall");
        }
        Grenades grenades(simulation);
        require(grenades.throwFrom({33,2,-8},{1,0,0},{},0,{5,8,45},.45f,world), "Test grenade failed to launch");
        VehicleLayer cars(simulation);
        cars.add({20,1,-7});
        const auto parked = cars.add({11,1,2});
        for (const auto& wheel : cars.pose(parked).wheels)
            require(wheel[3].x>11 && wheel[3].z<2, "Parked vehicle straddled a corner");
        cars.drive(0,0,0,false);
        cars.setPose(0,cars.pose(0),{0,0,-32});
        float approach=-7;
        bool bounced=false;
        for (int i=0;i<100;++i) {
            simulation->step(tick,[&](float dt){cars.beforeStep(dt);});
            const auto grenade = grenades.poses().at(0).center;
            require(grenade.x<35 && grenade.y>0, "Fast grenade escaped the map");
            if (i>4 && grenade.x<33) bounced=true;
            const auto pose=cars.pose(0);
            approach=std::min(approach,pose.chassis.center.z);
            require(pose.chassis.center.z>-15 && pose.chassis.center.y>0, "Car escaped the north wall");
            for (const auto& wheel:pose.wheels) require(wheel[3].z>-16, "Wheel escaped the north wall");
        }
        require(bounced && approach<-12 && inside(), "Missing rigid-body impact or ground support");
    }
    require(!simulation->mapLimits() && b3World_GetCounters(simulation->id()).bodyCount==0,
            "Scene teardown retained map walls");
}

void longWalls() {
    auto model=ground();
    model.draws.resize(1);
    model.draws[0].transform=glm::scale(glm::mat4(1),glm::vec3(3000,1,3000));
    CollisionWorld world(model);
    world.encloseMap();
    auto simulation=std::make_shared<PhysicsWorld>();
    PhysicsScene scene(simulation,world,{-3000,-50,-3000},{3000,120,3000});
    require(b3World_GetCounters(simulation->id()).bodyCount==4, "Expected four permanent barriers");
    auto def=b3DefaultBodyDef();
    def.type=b3_dynamicBody; def.position={-2998,1,2998}; def.linearVelocity={-40,0,40};
    def.gravityScale=0; def.isBullet=true;
    const auto body=b3CreateBody(simulation->id(),&def);
    auto shape=b3DefaultShapeDef(); shape.filter.categoryBits=ragdollBodyCategory;
    const b3Sphere sphere{{0,0,0},.2f};
    b3CreateSphereShape(body,&shape,&sphere);
    for (int i=0; i<20; ++i) {
        simulation->step(tick);
        const auto p=b3Body_GetPosition(body);
        require(p.x>-2999.85f && p.z<2999.85f, "High-speed body crossed the long-wall corner");
    }
    // Teleport beyond the hulls. Recovery must retain vertical and tangential motion.
    b3Body_SetTransform(body,{3050,1000,0},b3Body_GetRotation(body));
    b3Body_SetLinearVelocity(body,{20,-4,7});
    simulation->step(tick);
    const auto p=b3Body_GetPosition(body);
    const auto v=b3Body_GetLinearVelocity(body);
    require(p.x>2999 && p.x<2999.85f && p.y>999 && v.x==0 && v.y<-3 && v.z>6,
            "Escaped body did not recover cleanly");
}

void publishedMap(const char* path) {
    const auto model = loadModel(path);
    CollisionWorld world(model);
    world.encloseMap();
    const auto* limits = world.mapLimits();
    require(limits, "Missing published terrain boundary");
    // Sample the perimeter all the way to each corner. Extending an edge to
    // include an outlying road or building would leave unsupported positions.
    for (int axis : {0, 1}) for (int side : {0, 1}) for (int i = 0; i <= 16; ++i) {
        auto p = glm::mix(limits->minimum + .1f, limits->maximum - .1f, float(i)/16);
        p[axis] = side ? limits->maximum[axis] - .1f : limits->minimum[axis] + .1f;
        const auto point = limits->world(p, model.boundsMax.y + 10);
        require(world.groundAt(point.x, point.z, model.boundsMin.y-1, model.boundsMax.y+1, true).has_value(),
                "Missing terrain just inside the map wall");
        require(!world.contacts(point, .3f, 1.8f).empty(), "Missing contact along published map boundary");
    }
    std::cout << "Checked perimeter of " << path << '\n';
}
}

int main(int argc, char** argv) {
    try {
        if (argc == 1) { characters(); physics(); longWalls(); }
        for (int i = 1; i < argc; ++i) publishedMap(argv[i]);
    }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
