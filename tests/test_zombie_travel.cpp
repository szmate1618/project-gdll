#include "zombie_layer.hpp"
#include "navmesh_fixture.hpp"
#include "zombie_crowd.hpp"
#include <limits>
#include <algorithm>
#include "zombie_navigation.hpp"
#include "zombie_update_profile.hpp"
#include "simulation_clock.hpp"
#include "box_layer.hpp"
#include "door_layer.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
void quad(viewer::Model& model,const char* name,glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 d) {
    viewer::Primitive primitive;
    for (const auto p:{a,b,c,d}) { viewer::Vertex v;v.position=p;primitive.vertices.push_back(v); }
    primitive.indices={0,1,2,0,2,3};
    model.draws.push_back({model.primitives.size(),glm::mat4(1),name});
    model.primitives.push_back(std::move(primitive));
}
viewer::Model terrain(float grade=0,float y=0) {
    viewer::Model model;
    quad(model,"terrain",{-500,y-500*grade,-500},{-500,y-500*grade,500},
         {500,y+500*grade,500},{500,y+500*grade,-500});
    return model;
}
viewer::navmesh_path::Mesh openMesh() {
    using namespace viewer::navmesh_path;
    return Mesh({{-500,-500},{500,-500},{500,500},{-500,500}},{{0,4}},{{0,noPolygon},{1,noPolygon},{2,noPolygon},{3,noPolygon}});
}
viewer::ZombieLayer traveler(glm::vec3 start,glm::vec3 goal) {
    viewer::ZombieLayer layer;
    layer.assets.emplace_back();layer.instances.emplace_back();
    auto& instance=layer.instances[0];
    instance.transform=instance.restTransform=instance.restRoot=glm::translate(glm::mat4(1),start);
    layer.rebuildSpatialIndex();
    layer.enableNavigation(std::make_unique<viewer::ZombieNavigation>(openMesh(),1));
    layer.setScenarioDestinations({goal});
    return layer;
}
constexpr float dt=1.f/60;
const viewer::ZombiePlayer far{{10000,0,10000}};
void advance(viewer::ZombieLayer& layer,const viewer::CollisionWorld& world,const viewer::ZombiePlayer& player=far) {
    viewer::SimulationClock::instance().advance(dt);
    layer.updateBehavior(dt,player,world);
}
void sleepApproximation() {
    auto model = terrain(.1f);
    quad(model,"wall",{0,-10,-20},{0,10,-20},{0,10,20},{0,-10,20});
    viewer::CollisionWorld world(model);
    auto layer = traveler({-10,-1,0},{10,1,0});
    layer.setSleepTravel(true,world);
    for(int i=0;i<1200;++i) advance(layer,world);
    require(layer.scenarioFinished(0) && std::abs(layer.instances[0].restRoot[3].x-10) < .001f,
        "Sleep approximation must follow the preplanned route through ignored physical obstacles");
    require(layer.navigation()->stats().steeringCalls == 0 && layer.navigation()->stats().requests == 1,
        "Sleep approximation performed steering or runtime path searches");
    layer.setSleepTravel(false,world);
    require(std::abs(layer.instances[0].restRoot[3].y-1) < .01f, "Waking did not restore terrain height");
    auto approach = traveler({100,10,0},{-100,-10,0});
    approach.setSleepTravel(true,world);
    bool woke = false;
    for(int i=0;i<3000 && !woke;++i) { advance(approach,world,viewer::ZombiePlayer{{0,0,0}}); woke = approach.takeSleepTravelThreat(); }
    require(woke && approach.instances[0].restRoot[3].x >= 60 && approach.instances[0].restRoot[3].x < 61,
        "Coarse traveller must wake a sleeper before crossing 60 metres");
    const auto path = approach.navigation()->pathFor(0);
    approach.setSleepTravel(false,world);
    require(path && approach.navigation()->pathFor(0) == path, "Waking destroyed the prepared route");
    auto guarded = traveler({70,7,0},{50,5,0});
    guarded.setPerceptionEnabled(false); guarded.setSleepTravel(true,world);
    auto guard = viewer::ZombiePlayer{{0,0,0}}; guard.sleepGuard = true;
    for (int i = 0; i < 1200; ++i) {
        viewer::SimulationClock::instance().advance(dt);
        guarded.updateBehaviorForPlayers(dt,{guard,far},world,viewer::SimulationClock::instance().seconds());
        require(!guarded.takeSleepTravelThreat(), "Coarse travel bypassed guard visibility with a proximity wake-up");
    }
    require(guarded.scenarioFinished(0), "Automatic watch prevented coarse travel past a guard");
    auto ordinary = traveler({-10,-1,0},{10,1,0});
    advance(ordinary,world,viewer::ZombiePlayer{{-10,-1,10}});
    require(!ordinary.scenarioDestination(0), "Fixture failed to hand a traveller to ordinary perception");
    ordinary.instances[0].restRoot[3].y = ordinary.instances[0].restTransform[3].y = ordinary.instances[0].transform[3].y = 5;
    ordinary.rebuildSpatialIndex();
    ordinary.setSleepTravel(true,world); ordinary.setSleepTravel(false,world);
    require(ordinary.instances[0].restRoot[3].y == 5, "Waking moved an actor already owned by ordinary behaviour onto terrain");
}
void sleepPatrol() {
    const viewer::CollisionWorld world(terrain());
    const glm::vec3 a(0,0,0), b(1,0,0), c(1,0,1);
    auto patrol = traveler(a,b);
    patrol.setScenarioRoutes({b}, {{0, viewer::ZombieRouteMode::patrol, {c}}});
    const auto* nav = patrol.navigation();
    const auto requests = nav->stats().requests;
    const auto handle = nav->pathFor(0);
    patrol.setSleepTravel(true,world);
    const auto advanceSleep = [&](float seconds) { patrol.updateBehavior(seconds, far, world); };
    const auto feet = [&] { return glm::vec3(patrol.instances[0].restRoot[3]); };
    advanceSleep(1);
    require(glm::distance(feet(),glm::vec3(1,0,.2f)) < .001f && *patrol.scenarioDestination(0) == c,
            "Sleep discarded unused travel at an intermediate stop");
    advanceSleep(1);
    require(glm::distance(feet(),glm::vec3(1,0,.6f)) < .001f && *patrol.scenarioDestination(0) == b,
            "Sleep missed the reversal at the last stop");
    advanceSleep(1.5f);
    require(glm::distance(feet(),glm::vec3(.2f,0,0)) < .001f && *patrol.scenarioDestination(0) == b &&
            nav->stats().steeringCalls == 0 && nav->stats().requests == requests,
            "Sleep did not reverse at the original spawn on the same path");
    patrol.setSleepTravel(false,world);
    advance(patrol,world);
    require(nav->pathFor(0) == handle && feet().x > .2f && feet().z == 0, "Wake lost the active patrol leg");

    // Normal steering marks the final approach within 15 cm of B. Sleep
    // still has to cover the last few centimetres before turning toward C.
    patrol.setDistantScenarioTravelEnabled(false);
    for (int i = 0; i < 40 && feet().x < .90f; ++i) advance(patrol,world);
    const float gap = b.x - feet().x;
    require(gap > 0 && gap < .15f, "Expected to be approaching the first turn");
    patrol.setSleepTravel(true,world);
    advanceSleep(.5f);
    require(glm::distance(feet(),glm::vec3(1,0,.6f-gap)) < .001f && *patrol.scenarioDestination(0) == c,
            "Entering sleep on the final approach skipped the end of a leg");

    auto loop = traveler({-90,0,-80},{90,0,-80});
    loop.setScenarioRoutes({glm::vec3(90,0,-80)}, {{0,viewer::ZombieRouteMode::circular,{{90,0,80}}}});
    loop.setSleepTravel(true,world);
    loop.updateBehavior(500,viewer::ZombiePlayer{{0,0,0}},world);
    require(loop.takeSleepTravelThreat() && *loop.scenarioDestination(0) == glm::vec3(-90,0,-80) &&
            glm::vec3(loop.instances[0].restRoot[3]) == glm::vec3(90,0,80),
            "A circular closing leg swept through a sleeper");
    loop.updateBehavior(210,far,world);
    require(*loop.scenarioDestination(0) == glm::vec3(90,0,-80) && loop.instances[0].restRoot[3].x > -90 &&
            !loop.scenarioFinished(0), "Circular patrol did not resume from spawn during sleep");
}

void reverseAroundObstacle() {
    const viewer::CollisionWorld world(terrain());
    const glm::vec3 a(1,0,4.5f), b(7,0,4.5f);
    auto patrol = traveler(a,b);
    patrol.enableNavigation(std::make_unique<viewer::ZombieNavigation>(
        test_navmesh::convexSquares(8,8,{{3,3},{3,4},{3,5}}),1));
    patrol.setScenarioRoutes({b}, {{0,viewer::ZombieRouteMode::patrol,{}}});
    const auto* nav = patrol.navigation();
    const auto path = nav->pathFor(0);
    require(!nav->segmentClear(a,b), "Patrol obstacle fixture has a direct path");
    for (const auto goal : {b,a,b}) {
        require(*patrol.scenarioDestination(0) == goal, "Single-goal patrol did not turn around");
        for (int i = 0; i < 650 && *patrol.scenarioDestination(0) == goal; ++i) {
            const auto before = glm::vec3(patrol.instances[0].restRoot[3]);
            advance(patrol,world);
            require(nav->segmentClear(before,glm::vec3(patrol.instances[0].restRoot[3])),
                    "Reverse navigation cut through an obstacle");
        }
        require(glm::distance(goal,glm::vec3(patrol.instances[0].restRoot[3])) < .001f &&
                nav->pathFor(0) == path && nav->stats().requests == 1, "Patrol lost the original detour");
    }
}

void sleepHordeMembership() {
    const viewer::CollisionWorld world(terrain());
    viewer::ZombieLayer layer; layer.assets.emplace_back(); layer.instances.resize(2);
    for (std::size_t id = 0; id < 2; ++id) {
        auto& instance = layer.instances[id];
        instance.transform = instance.restTransform = instance.restRoot =
            glm::translate(glm::mat4(1),glm::vec3(id ? 59.f : 1.f,0,0));
    }
    layer.rebuildSpatialIndex();
    std::vector<std::size_t> candidates{99};
    layer.queryScenarioTravelersNear({},60,candidates);
    require(candidates.empty(), "An ordinary population must not trigger horde proximity wake-ups");
    layer.enableNavigation(std::make_unique<viewer::ZombieNavigation>(openMesh(),2));
    layer.setScenarioRoutes({std::nullopt,glm::vec3(55,0,0)});
    layer.queryScenarioTravelersNear({},60,candidates);
    require(candidates == std::vector<std::size_t>{1}, "Idle zombies must not inherit a nearby travel horde's wake-up eligibility");
    layer.queryScenarioTravelersNear({},58,candidates);
    require(candidates.empty(), "Travel-horde proximity must respect the sixty-metre range");
    advance(layer,world,viewer::ZombiePlayer{{59,0,5}});
    require(!layer.scenarioDestination(1), "Horde fixture did not switch from travel to pursuit");
    layer.queryScenarioTravelersNear({},60,candidates);
    require(candidates == std::vector<std::size_t>{1}, "Pursuit must not erase configured horde membership");
    layer.instances[1].ragdoll = true; layer.rebuildSpatialIndex();
    layer.queryScenarioTravelersNear({},60,candidates);
    require(candidates.empty(), "A dead travel-horde member must not wake sleepers");
    layer.instances[1].ragdoll = false; layer.instances[1].removed = true; layer.rebuildSpatialIndex();
    layer.queryScenarioTravelersNear({},60,candidates);
    require(candidates.empty(), "A removed travel-horde member must not wake sleepers");
    auto arrived = traveler({59,0,0},{59,0,0}); arrived.setPerceptionEnabled(false);
    advance(arrived,world); require(arrived.scenarioFinished(0), "Horde fixture did not finish its route");
    arrived.queryScenarioTravelersNear({},60,candidates);
    require(candidates == std::vector<std::size_t>{0}, "Arrival must not erase configured horde membership");
}
void ledgeOnRoute() {
    auto model = terrain();
    quad(model, "terrain", {-5,2,-5}, {-5,2,5}, {0,2,5}, {0,2,-5});
    const viewer::CollisionWorld world(model);
    for (bool distant : {false,true}) {
        auto layer = traveler({-1,2,0}, {3,0,0});
        layer.setPerceptionEnabled(false);
        layer.setDistantScenarioTravelEnabled(distant);
        int airborne = 0;
        for (int tick = 0; tick < 300 && !layer.scenarioFinished(0); ++tick) {
            const auto before = glm::vec3(layer.instances[0].restRoot[3]);
            advance(layer, world);
            const auto feet = glm::vec3(layer.instances[0].restRoot[3]);
            require(before.y - feet.y < .12f && feet.y >= 0, "A traveler snapped down a ledge");
            require(feet.x - before.x <= .0201f, "A traveler took a second walking step during a fall");
            if (feet.y > 0 && feet.y < 2) ++airborne;
        }
        require(airborne >= 37 && airborne <= 39 && layer.scenarioFinished(0) &&
                glm::distance(glm::vec3(layer.instances[0].restRoot[3]), glm::vec3(3,0,0)) < .001f &&
                layer.navigation()->stats().requests == 1, "A fall must resume the original route on landing");
    }
}
void modesAndGround() {
    for (float grade:{0.f,.03f}) for(bool optimized:{false,true}) {
        const viewer::CollisionWorld world(terrain(grade));
        auto layer=traveler({-10,-10*grade,-10},{100,100*grade,-10});
        layer.setPerceptionEnabled(false);layer.setDistantScenarioTravelEnabled(optimized);
        viewer::zombie_profile::Profile profile;
        for(int frame=0;frame<120;++frame) {
            const auto before=glm::vec3(layer.instances[0].restRoot[3]);
            { viewer::zombie_profile::Capture capture(&profile);advance(layer,world); }
            const auto feet=glm::vec3(layer.instances[0].restRoot[3]);
            require(feet.x>before.x && feet.x-before.x<=1.2f*dt+.0001f,"Traveler motion paused or exceeded the speed bound");
            require(std::abs(feet.y-grade*feet.x)<.00005f,"Smooth traveler feet left the rendered ground");
            require(layer.navigation()->segmentClear(before,feet),"Traveler step escaped navmesh coverage");
        }
        require(std::abs(layer.instances[0].restRoot[3].x-(-10+2.4f))<.002f,"Traveler lost elapsed simulation time");
        const bool low=optimized;
        require(low?(profile.travelerPlans>=19 && profile.travelerPlans<=22):profile.travelerPlans==0,
                "Traveler planning cadence differs from 10 Hz");
        require(layer.navigation()->stats().steeringCalls<=(low?22u:120u),"Distant planning still steers every frame");
        require(layer.navigation()->stats().requests==1,"Traveler requested a runtime path");
    }
}
void profileSeparatesTravelAndPursuit() {
    const viewer::CollisionWorld world(terrain());
    const viewer::ZombiePlayer player{{-10,0,1}}; // Inside immediate recognition range for all 120 profiled steps.
    for (const bool perception : {false,true}) {
        auto control=traveler({-10,0,-10},{100,0,-10});
        auto measured=traveler({-10,0,-10},{100,0,-10});
        control.setPerceptionEnabled(perception);measured.setPerceptionEnabled(perception);
        control.setPerceptionStaggering(false);measured.setPerceptionStaggering(false);
        viewer::zombie_profile::Profile profile;
        for (int frame=0;frame<120;++frame) {
            viewer::SimulationClock::instance().advance(dt);
            control.updateBehavior(dt,player,world);
            { viewer::zombie_profile::Capture capture(&profile);measured.updateBehavior(dt,player,world); }
            const auto& a=control.instances[0];const auto& b=measured.instances[0];
            require(a.restRoot==b.restRoot && a.walkSeconds==b.walkSeconds && a.walking==b.walking && a.running==b.running,
                    "Enabling profiling changed authoritative movement or animation");
        }
        require(profile.steps==120,"Profile lost simulation steps");
        require(profile.behaviorStates[3]==(perception?120u:0u),
                "Scenario travel was counted as chasing, or pursuit was omitted");
        require(profile.chaseStarts==(perception?1u:0u),"Chase-start profiling counted ongoing pursuit as activation");
        require((measured.scenarioDestination(0)!=nullptr)==!perception,
                "Profile fixture failed to distinguish scenario travel from a perception handoff");
    }
}
void allPlayersAndTransitions() {
    const viewer::CollisionWorld world(terrain());
    auto layer=traveler({-10,0,-10},{100,0,-10});layer.setPerceptionEnabled(false);
    for(int i=0;i<10;++i) advance(layer,world);
    for(int i=0;i<10;++i) {
        const auto feet=glm::vec3(layer.instances[0].restRoot[3]);
        const auto calls=layer.navigation()->stats().steeringCalls;
        layer.updateBehaviorForPlayers(dt,{far,viewer::ZombiePlayer{feet+glm::vec3(0,0,100)}},world,0);
        require(layer.navigation()->stats().steeringCalls==calls+1,"A second nearby player did not restore full updates");
        require(glm::distance(feet,glm::vec3(layer.instances[0].restRoot[3]))<=1.2f*dt+.0001f,"Near transition caught up a future position");
    }
    for(int i=0;i<12;++i) advance(layer,world);
    const auto calls=layer.navigation()->stats().steeringCalls;
    layer.setDistantScenarioTravelEnabled(false);
    for(int i=0;i<6;++i) advance(layer,world);
    require(layer.navigation()->stats().steeringCalls==calls+6,"Comparison mode retained a pending coarse segment");

    auto visible=traveler({-10,0,-10},{100,0,-10});
    for(int i=0;i<60;++i) advance(visible,world);
    const auto before=glm::vec3(visible.instances[0].restRoot[3]);
    const auto forward=glm::vec3(visible.instances[0].restRoot[2]);
    advance(visible,world,viewer::ZombiePlayer{before+forward*10.f});
    require(!visible.scenarioDestination(0) && !visible.navigation()->pathFor(0),"Perception failed to abandon a coarse route");
    require(glm::distance(before,glm::vec3(visible.instances[0].restRoot[3]))<=3*dt+.0001f,"Perception advanced both movement systems");
    require(visible.navigation()->stats().requests==1,"Behavior handoff requested a path");
}
void arrivalAndReplacement() {
    viewer::CollisionWorld world(terrain());
    auto layer=traveler({-10,0,-10},{-9.82f,0,-10});layer.setPerceptionEnabled(false);
    for(int i=0;i<40;++i) advance(layer,world);
    require(layer.scenarioFinished(0) && !layer.instances[0].walking,"Coarse traveler did not arrive and stop");
    require(std::abs(layer.instances[0].restRoot[3].x+9.82f)<.0001f && !layer.navigation()->pathFor(0),"Arrival overshot or retained a path");
    auto moving=traveler({-10,0,-10},{100,0,-10});moving.setPerceptionEnabled(false);
    advance(moving,world);
    world=viewer::CollisionWorld(terrain(0,-.1f));
    advance(moving,world);
    require(std::abs(moving.instances[0].restRoot[3].y+.1f)<.0001f,"Pending traveler endpoint survived world replacement");
}
void representableCorners() {
    viewer::Model model;
    quad(model,"terrain",{-5000,0,-5000},{-5000,0,5000},{5000,0,5000},{5000,0,-5000});
    const viewer::CollisionWorld world(model);
    for(bool tinyCorner:{false,true}) for(bool distant:{false,true}) for(bool forceFallback:{false,true}) {
        if (forceFallback && !distant) continue;
        // The second corner's Z is just above a representable float. Extending
        // the incoming direction still rounds below its outgoing boundary.
        const double x=tinyCorner?3000.00001:3060.119;
        const double z=tinyCorner?1000.00000001:-2539.732;
        const double scale=tinyCorner?1:1.07;
        auto mesh=tinyCorner?test_navmesh::convexSquares(3,2,{{1,0}}):
            test_navmesh::convexSquares(10,8,{{4,0},{4,1},{4,2},{4,3},{4,4},{4,5}});
        auto vertices=mesh.vertices();
        for(auto& point:vertices) { point.x=x+point.x*scale;point.z=z+point.z*scale; }
        mesh=viewer::navmesh_path::Mesh(std::move(vertices),mesh.polygons(),mesh.edges());
        viewer::ZombieNavigation navigation(std::move(mesh),1);
        glm::vec3 feet(float(x+(tinyCorner?.95:1.5)*scale),0,float(z+(tinyCorner?1:1.5)*scale));
        const glm::vec3 goal(float(x+(tinyCorner?2.5:8.5)*scale),0,float(z+(tinyCorner?.5:1.5)*scale));
        require(navigation.plan(0,feet,goal),"Corner regression failed cold planning");
        viewer::ZombieCrowd crowd;crowd.reset(1);crowd.update(0,feet);
        viewer::WalkingGroundCache ground;viewer::ContactCandidates contacts;viewer::TravelerPlan plan;
        for(int frame=0;frame<1600 && glm::length(feet-goal)>1e-4f;++frame) {
            crowd.beginStep();
            if (forceFallback) plan.fallbackSeconds=.25f;
            const auto step=viewer::moveScenarioTraveler(0,feet,dt,world,navigation,crowd,ground,contacts,plan,distant);
            require(navigation.segmentClear(feet,step.movement.feet),"Corner recovery cut across blocked mesh");
            const float tolerance=2*std::numeric_limits<float>::epsilon()*std::max({1.f,std::abs(feet.x),std::abs(feet.z)});
            require(glm::length(glm::vec2(step.movement.feet.x-feet.x,step.movement.feet.z-feet.z))<=1.2f*dt+tolerance,
                    "Corner recovery teleported instead of walking");
            navigation.recordMovement(0,feet,step.movement.feet,dt);feet=step.movement.feet;crowd.update(0,feet);
        }
        if(glm::length(feet-goal)>1e-4f) {
            std::cerr<<"Corner case tiny="<<tinyCorner<<" distant="<<distant<<" feet="<<feet.x<<','<<feet.z<<" goal="<<goal.x<<','<<goal.z<<'\n';
            throw std::runtime_error("Representable corner stalled before its destination");
        }
        require(navigation.stats().requests==1,"Corner recovery searched for another path");
    }
}
void pinnedTrunk() {
    const glm::vec3 start{-.56f,0,0}, goal{6,0,0};
    const viewer::CollisionWorld world(terrain(),{{{0,0,0},.25f,4}});
    viewer::ZombieNavigation navigation(openMesh(),1);
    require(navigation.plan(0,start,goal),"Could not plan tree bypass fixture");
    int side=0;
    glm::vec2 first,second;
    require(navigation.trunkBypass(0,start,world,side,first) && side && std::abs(first.y)>.8f,
            "A pinned body needs a committed tangent past the trunk");
    side=-side;
    require(navigation.trunkBypass(0,start,world,side,second) && first.y*second.y<0,
            "A blocked tangent must be able to retry the opposite side");
    const viewer::CollisionWorld grove(terrain(),{{{0,0,0},.25f,4},{{start.x,0,second.y},.25f,4}});
    require(!navigation.trunkBypass(0,start,grove,side,second),
            "A retry must reject a second trunk on the chosen side");
    // When the forward tangent runs into masonry the first clear step
    // leads away from the destination. Keep turning around the same side.
    auto model=terrain();
    quad(model,"building_test_walls",{-.6f,0,.3f},{-.6f,0,3},{-.6f,3,3},{-.6f,3,.3f});
    const viewer::CollisionWorld wall(model,{{{0,0,0},.25f,4}});
    glm::vec3 feet{0,0,.56f};
    require(navigation.plan(0,feet,{-4,0,-1}),"Could not plan tree and wall fixture");
    side=0;
    for (int i=0;i<8;++i) {
        glm::vec2 target;
        if (!navigation.trunkBypass(0,feet,wall,side,target)) break;
        if (!i) require(target.x>0,"A blocked forward tangent requires backing out");
        const auto a=glm::vec2(feet.x,feet.z), delta=target-a;
        const float t=std::clamp(-glm::dot(a,delta)/glm::dot(delta,delta),0.f,1.f);
        require(glm::length(a+delta*t)>=.55f,"A bypass chord cut through a trunk");
        feet={target.x,0,target.y};
    }
    require(feet.z<-.55f,"Turning back prematurely left the tree between the actor and its route");
    for (bool distant : {false,true}) {
        auto layer=traveler(start,goal);
        layer.setPerceptionEnabled(false);
        layer.setDistantScenarioTravelEnabled(distant);
        auto before=start;
        for (int i=0;i<600 && !layer.scenarioFinished(0);++i) {
            advance(layer,world);
            const auto feet=glm::vec3(layer.instances[0].restRoot[3]);
            require(glm::distance(before,feet)<=1.2f*dt+.0001f && glm::length(glm::vec2(feet.x,feet.z))>=.55f,
                    "Trunk recovery skipped a step or penetrated the tree");
            before=feet;
        }
        require(glm::distance(before,goal)<.001f && layer.navigation()->stats().requests==1,
                "Trunk recovery must resume the original route without another search");
    }
}
void raisedRailing() {
    auto model=terrain();
    quad(model,"building_test_walls",{-10,0,0},{10,0,0},{10,3,0},{-10,3,0});
    quad(model,"building_test_balcony_railings",{0,1.35f,0},{0,1.35f,1.2f},{0,2.35f,1.2f},{0,2.35f,0});
    const viewer::CollisionWorld world(model);
    for (bool distant : {false,true}) {
        const glm::vec3 start{-1,0,.37f},goal{5,0,.37f};
        auto layer=traveler(start,goal);
        layer.setPerceptionEnabled(false);
        layer.setDistantScenarioTravelEnabled(distant);
        auto before=start;
        for (int i=0;i<600 && glm::distance(before,goal)>.001f;++i) {
            advance(layer,world);
            const auto feet=glm::vec3(layer.instances[0].restRoot[3]);
            require(glm::distance(before,feet)<=1.2f*dt+.0001f,"Railing recovery skipped a step");
            require(feet.z>=.349f && (std::abs(feet.x)>.01f || feet.z>=1.49f),
                "Railing recovery crossed a wall or the raised obstruction");
            before=feet;
        }
        require(glm::distance(before,goal)<.001f && layer.navigation()->stats().requests==1,
            "A short raised railing must be bypassed along the existing route");
    }

    // Replace a route while the actor is still walking around the obstacle.
    // The next command must obey the new path immediately.
    viewer::ZombieNavigation navigation(openMesh(),1);
    glm::vec3 feet{-1,0,.37f};
    require(navigation.plan(0,feet,{5,0,.37f}),"Could not plan the railing fixture");
    viewer::ZombieCrowd crowd;crowd.reset(1);crowd.update(0,feet);
    viewer::WalkingGroundCache ground;viewer::ContactCandidates contacts;viewer::TravelerPlan plan;
    const auto step=[&] {
        const auto before=feet;
        crowd.beginStep(dt);
        feet=viewer::moveScenarioTraveler(0,feet,dt,world,navigation,crowd,ground,contacts,plan,true).movement.feet;
        navigation.recordMovement(0,before,feet,dt);
        crowd.update(0,feet);
    };
    for (int i=0;i<150 && feet.z<.6f;++i) step();
    require(feet.z>=.6f && feet.z<.7f,"Fixture never began a sidestep");
    require(navigation.plan(0,feet,feet-glm::vec3(3,0,0)),"Could not replace the railing route");
    const auto turn=feet;
    step();
    require(feet.x<turn.x && std::abs(feet.z-turn.z)<.001f,"A replacement route retained stale lateral motion");
}
void obstacleFallback() {
    auto model=terrain();
    quad(model,"building_test_walls",{0,0,-20},{0,0,20},{0,3,20},{0,3,-20});
    viewer::CollisionWorld world(model,{{{-2,0,3},.15f,5}});
    viewer::ContactCandidates cache;
    require(!world.simpleTravelerClear({-1,0,0},{1,0,0},.3f,1.8f,cache),"Simple wall sweep missed a crossing");
    require(!world.simpleTravelerClear({-3,0,3},{-1,0,3},.3f,1.8f,cache),"Simple trunk sweep missed a crossing");
    require(world.simpleTravelerClear({-3,0,-3},{-2,0,-3},.3f,1.8f,cache),"Clear outdoor segment unnecessarily failed");
    auto layer=traveler({-1,0,0},{10,0,0});layer.setPerceptionEnabled(false);
    viewer::zombie_profile::Profile profile;
    for(int i=0;i<120;++i) {
        { viewer::zombie_profile::Capture capture(&profile);advance(layer,world); }
        require(layer.instances[0].restRoot[3].x<=-.349f,"Distant traveler crossed a physical wall");
        require(std::abs(layer.instances[0].restRoot[3].z)<.001f,
                "An unbroken wall must not trigger a speculative sidestep");
    }
    using Failure=viewer::zombie_profile::TravelerFailure;
    using Solver=viewer::zombie_profile::TravelerSolver;
    require(profile.travelerFailures[std::size_t(Failure::sceneClearance)]>0 &&
            profile.travelerSolverSteps[std::size_t(Solver::fallback)]==profile.travelerFallbacks,
            "Wall rejection must identify the scene-clearance fallback and its full solver call");
    require(profile.travelerSceneRejects[std::size_t(viewer::zombie_profile::TravelerSceneReject::wall)]>0,
            "Scene-clearance diagnostics must distinguish a physical wall from other conservative rejections");
    require(profile.travelerSolverSteps[std::size_t(Solver::cooldown)]>profile.travelerFallbacks &&
            profile.travelerSolverSteps[std::size_t(Solver::direct)]==0,
            "Fallback cooldown updates must be distinguished from nearby full movement");
    require(layer.navigation()->stats().steeringCalls<32,"A blocked distant traveler still refreshes navigation every frame");
    const auto physics=std::make_shared<viewer::PhysicsWorld>();viewer::BoxLayer boxes(physics);
    boxes.add({-2,.5f,-3},{.5f,1,.5f});world.setBoxes(&boxes);
    require(!world.simpleTravelerClear({-3,0,-3},{-1,0,-3},.3f,1.8f,cache),"A newly inserted prop was ignored");
}
void conservativeSlopeFallback() {
    constexpr float grade=.2f;
    const viewer::CollisionWorld world(terrain(grade));
    auto layer=traveler({-10,-10*grade,-10},{100,100*grade,-10});
    layer.setPerceptionEnabled(false);
    viewer::zombie_profile::Profile profile;
    for (int frame=0;frame<120;++frame) {
        viewer::zombie_profile::Capture capture(&profile);
        advance(layer,world);
    }
    const auto feet=glm::vec3(layer.instances[0].restRoot[3]);
    require(std::abs(feet.x-(-10+2.4f))<.002f && std::abs(feet.y-grade*feet.x)<.00005f,
            "Conservative slope fallback must retain normal speed and rendered-ground support");
    require(profile.travelerSceneRejects[std::size_t(viewer::zombie_profile::TravelerSceneReject::surface)]>0 &&
            profile.travelerFailures[std::size_t(viewer::zombie_profile::TravelerFailure::sceneClearance)]>0,
            "A passable slope must identify conservative surface rejection, not imply an actual collision");
    require(layer.navigation()->stats().steeringCalls<32,"Physical slope fallback lost the distant navigation cadence");
}
void fallbackNavigationInvalidation() {
    const auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer boxes(physics);boxes.add({0,.5f,5},{.5f,1,.5f});
    viewer::CollisionWorld world(terrain(.2f));world.setBoxes(&boxes);
    viewer::ZombieNavigation navigation(openMesh(),1);
    glm::vec3 feet(0);
    require(navigation.plan(0,feet,{10,2,0}),"Fallback fixture failed to plan");
    viewer::ZombieCrowd crowd;crowd.reset(1);crowd.update(0,feet);
    viewer::WalkingGroundCache ground;viewer::ContactCandidates contacts;viewer::TravelerPlan plan;
    const auto step=[&] {
        const auto before=feet;
        crowd.beginStep(dt);
        const auto moved=viewer::moveScenarioTraveler(0,feet,dt,world,navigation,crowd,ground,contacts,plan,true);
        feet=moved.movement.feet;
        require(glm::length(glm::vec2(feet.x-before.x,feet.z-before.z))<=1.2f*dt+.0001f,
                "Cached fallback caught up blocked distance");
        require(navigation.segmentClear(before,feet),"Cached fallback escaped its mesh");
        navigation.recordMovement(0,before,feet,dt);crowd.update(0,feet);
    };
    step();
    const float boxX=feet.x+.6f;
    boxes.setPose(0,{boxX,.5f,0},{1,0,0,0});
    for (int i=0;i<8;++i) step();
    require(feet.x<=boxX-.55f+.002f,"A moving box was ignored between fallback navigation refreshes");
    boxes.setPose(0,{0,.5f,5},{1,0,0,0});
    require(navigation.plan(0,feet,{10,2,0}),"Could not replace fallback path");
    plan.fallbackSeconds=.25f;step();
    require(plan.fallbackNavigationSeconds>dt,"Fallback fixture did not retain a sampled command");
    navigation.reset(0);
    const auto stopped=feet;step();
    require(feet==stopped,"Reset navigation retained a stale fallback command");
    require(navigation.plan(0,feet,feet+glm::vec3(-1,0,0)),"Could not replan a reverse route");
    step();
    require(feet.x<stopped.x,"A replacement path failed to invalidate the cached direction");
    world=viewer::CollisionWorld(terrain(0,-.1f));step();
    require(std::abs(feet.y+.1f)<.0001f,"Fallback cache survived replacement ground geometry");
}
void fallbackDoorPoses() {
    const auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorPanel panel;
    panel.hinge={-.5f,0,0};panel.center={0,1,0};panel.halfExtents={.5f,1,.04f};
    panel.outward={0,0,1};panel.closedTransform=glm::translate(glm::mat4(1),panel.center);
    viewer::DoorLayer doors({panel},physics);
    const viewer::CollisionWorld world(terrain(),{},&doors);
    auto layer=traveler({0,0,.5f},{0,0,-2});layer.setPerceptionEnabled(false);
    doors.setAngle(0,1.5707963f);advance(layer,world);
    doors.setAngle(0,0);
    for (int i=0;i<30;++i) {
        advance(layer,world);
        require(layer.instances[0].restRoot[3].z>=.339f,"A closing door was ignored by cached fallback navigation");
    }
    doors.setAngle(0,1.5707963f);
    for (int i=0;i<180;++i) advance(layer,world);
    require(layer.scenarioFinished(0) && std::abs(layer.instances[0].restRoot[3].z+2)<.0001f,
            "Reopened doorway failed to release cached fallback movement");
}
void terrainSeam() {
    // Two walkable slopes meet at a diagonal. The trailing triangle catches
    // the rounded foot as the actor starts down the steeper face.
    viewer::Model model;
    quad(model,"terrain",{0,0,0},{0,4.48404f,14.99976f},{14.99994f,.231796f,14.99976f},
         {14.99994f,-4.87811f,0});
    const viewer::CollisionWorld world(model);
    const glm::vec3 start{7.397766f,.020263f,7.12158f};
    auto goal=start+glm::vec3(3.6f,0,-.647f);
    goal.y=world.walkingGroundAt(goal.x,goal.z,-5,5).value().height;
    for (bool distant : {false,true}) {
        auto layer=traveler(start,goal);
        layer.setPerceptionEnabled(false);
        layer.setDistantScenarioTravelEnabled(distant);
        auto before=start;
        for (int i=0;i<480 && !layer.scenarioFinished(0);++i) {
            advance(layer,world);
            const auto feet=glm::vec3(layer.instances[0].restRoot[3]);
            const auto ground=world.walkingGroundAt(feet.x,feet.z,-5,5);
            require(ground && std::abs(feet.y-ground->height)<.05f &&
                    glm::length(glm::vec2(feet.x-before.x,feet.z-before.z))<=1.2f*dt+.0001f,
                    "Terrain recovery lost support or skipped a step");
            before=feet;
        }
        require(glm::distance(before,goal)<.001f && layer.navigation()->stats().requests==1,
                "A terrain seam stopped the traveler on its original route");
    }
}
void distantCrowdQueue() {
    viewer::CollisionWorld world(terrain());
    viewer::ZombieNavigation navigation(openMesh(),1);
    glm::vec3 feet(0);
    require(navigation.plan(0,feet,{10,0,0}),"Queue fixture requires a route");
    viewer::ZombieCrowd crowd;crowd.reset(2);crowd.update(0,feet);crowd.update(1,{100,0,100});
    viewer::WalkingGroundCache ground;viewer::ContactCandidates contacts;viewer::TravelerPlan plan;
    viewer::zombie_profile::Profile profile;
    const auto step=[&] {
        const auto before=feet;
        crowd.beginStep(dt);
        {
            viewer::zombie_profile::Capture capture(&profile);
            feet=viewer::moveScenarioTraveler(0,feet,dt,world,navigation,crowd,ground,contacts,plan,true).movement.feet;
        }
        require(glm::length(glm::vec2(feet.x-before.x,feet.z-before.z))<=1.2f*dt+.0001f,
                "Releasing a crowd blocker caused a catch-up step");
        require(navigation.segmentClear(before,feet),"A queued traveler escaped the mesh");
        navigation.recordMovement(0,before,feet,dt);crowd.update(0,feet);
    };
    step();
    const auto blocker=feet+glm::vec3(.64f,0,0);crowd.update(1,blocker);
    for (int i=0;i<30;++i) {
        step();
        require(glm::length(feet-blocker)>=.6f-.0001f,"Cached navigation passed through a newly nearby zombie");
    }
    require(profile.travelerCrowdStops>0 && profile.travelerFallbacks==0 &&
            navigation.stats().steeringCalls<16,"An ordinary queue must wait without entering collision cooldown");
    const auto stopped=feet;crowd.update(1,{100,0,100});
    for (int i=0;i<120;++i) step();
    require(feet.x>stopped.x+2.3f,"Cached navigation failed to resume after the crowd cleared");
    const auto waitBehind=[&](float offset) {
        crowd.update(1,feet+glm::vec3(offset,0,0));
        for (int i=0;i<24;++i) {
            step();
            if (plan.crowdMotion==viewer::TravelerPlan::CrowdMotion::waiting && plan.remaining>dt) return;
        }
        throw std::runtime_error("Queue fixture requires an unexpired stationary command");
    };
    waitBehind(.60f);
    const auto queued=feet;
    crowd.update(1,{100,0,100});
    require(navigation.plan(0,feet,feet-glm::vec3(1,0,0)),"Could not reverse a queued route");
    step();
    require(feet.x<queued.x,"A queued traveler used stale steering after its route was replaced");

    waitBehind(-.60f);
    const auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer boxes(physics);
    boxes.add(feet+glm::vec3(0,.5f,.58f),{.5f,1,.5f});
    world.setBoxes(&boxes);
    const auto fallbacks=profile.travelerFallbacks;
    step();
    require(profile.travelerFallbacks>fallbacks,"A new live prop beside a held position must trigger collision checks");
    world.setBoxes(nullptr);
    waitBehind(-.60f);
    const auto refreshes=profile.travelerPlans;
    world.setRuntimeGeometry(terrain(0,.1f));
    step();
    require(profile.travelerPlans>refreshes,"A streamed support change must invalidate a held position");
    crowd.update(1,{100,0,100});step();
    require(std::abs(feet.y-.1f)<.0001f,"A released traveler must step onto the replacement terrain");
}
void crowdSlideAndLiveObstacle() {
    const auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer boxes(physics);
    boxes.add({10,.5f,10},{.5f,1,.5f});
    viewer::CollisionWorld world(terrain());
    world.setBoxes(&boxes);
    viewer::ZombieNavigation navigation(openMesh(),1);
    glm::vec3 feet(0);
    require(navigation.plan(0,feet,{10,0,0}),"Slide fixture requires a route");
    viewer::ZombieCrowd crowd;
    crowd.reset(2); crowd.update(0,feet);
    const glm::vec3 blocker{.535f,0,.30f};
    crowd.update(1,blocker);
    viewer::WalkingGroundCache ground;
    viewer::ContactCandidates contacts;
    viewer::TravelerPlan plan;
    viewer::zombie_profile::Profile profile;
    const auto step=[&] {
        const auto start=feet;
        crowd.beginStep(dt);
        viewer::zombie_profile::Capture capture(&profile);
        feet=viewer::moveScenarioTraveler(0,start,dt,world,navigation,crowd,ground,contacts,plan,true).movement.feet;
        require(glm::distance(start,feet)<=1.2f*dt+.0001f && navigation.segmentClear(start,feet),
                "A corrected step must respect speed and route coverage");
        navigation.recordMovement(0,start,feet,dt);crowd.update(0,feet);
    };
    for (int i=0;i<12 && !profile.travelerCrowdSlides;++i) step();
    require(feet.z<0 && glm::distance(feet,blocker)>=.5999f &&
            profile.travelerCrowdSlides>0 && profile.travelerFallbacks==0,
            "A clear lateral crowd slide should advance around its neighbor");
    const float boxX=feet.x+.56f;
    boxes.setPose(0,{boxX,.5f,feet.z},{1,0,0,0});
    crowd.update(1,{100,0,100});
    for (int i=0;i<12;++i) {
        step();
        require(feet.x<=boxX-.55f+.002f && profile.travelerFallbacks>0,
                "A prop entering a corrected command must restore physical collision immediately");
    }
    boxes.setPose(0,{10,.5f,10},{1,0,0,0});
    for (int i=0;i<25;++i) step();
    require(feet.x>boxX-.3f,"The traveler must resume after a prop moves away");
}

void crowdSlideAtNavmeshEdge() {
    using namespace viewer::navmesh_path;
    Mesh mesh({{-10,0},{10,0},{10,10},{-10,10}},{{0,4}},
              {{0,noPolygon},{1,noPolygon},{2,noPolygon},{3,noPolygon}});
    viewer::ZombieNavigation navigation(std::move(mesh),1);
    const viewer::CollisionWorld world(terrain());
    glm::vec3 feet{0,0,.001f};
    require(navigation.plan(0,feet,{5,0,.001f}),"Mesh-edge fixture requires a covered straight route");
    viewer::ZombieCrowd crowd;
    crowd.reset(2);crowd.update(0,feet);crowd.update(1,feet+glm::vec3(.535f,0,.30f));
    viewer::WalkingGroundCache ground;
    viewer::ContactCandidates contacts;
    viewer::TravelerPlan plan;
    viewer::zombie_profile::Profile profile;
    viewer::zombie_profile::Capture capture(&profile);
    // Stay blocked beyond the passing delay, with the preferred side off-mesh.
    for (int i=0;i<180;++i) {
        const auto before=feet;
        crowd.beginStep(dt);
        feet=viewer::moveScenarioTraveler(0,feet,dt,world,navigation,crowd,ground,contacts,plan,true).movement.feet;
        require(navigation.segmentClear(before,feet) && feet.z>=0,"Crowd slide crossed the navmesh boundary");
        navigation.recordMovement(0,before,feet,dt);crowd.update(0,feet);
    }
    require(profile.travelerFailures[std::size_t(viewer::zombie_profile::TravelerFailure::sliceCoverage)]>0,
            "Mesh-edge fixture must reject the corrected step");
}

}
int main() {
    try {
        viewer::SimulationClock::instance().reset();
        sleepApproximation(); sleepPatrol(); reverseAroundObstacle(); sleepHordeMembership();
        ledgeOnRoute();
        modesAndGround();profileSeparatesTravelAndPursuit();allPlayersAndTransitions();arrivalAndReplacement();representableCorners();pinnedTrunk();raisedRailing();obstacleFallback();conservativeSlopeFallback();fallbackNavigationInvalidation();fallbackDoorPoses();
        terrainSeam();distantCrowdQueue();crowdSlideAndLiveObstacle();crowdSlideAtNavmeshEdge();
        std::cout<<"Scenario traveler tests passed\n";return 0;
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
}
