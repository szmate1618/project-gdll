#include "server/campaign_session.hpp"
#include "house_navigation.hpp"
#include "physics_scene.hpp"
#include "vehicle_player.hpp"
#include "simulation_clock.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace {
using namespace multiplayer;
void check(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}
glm::vec2 xz(glm::vec3 p) { return {p.x,p.z}; }
std::size_t living(const Scene& scene) {
    return std::count_if(scene.zombies.instances.begin(),scene.zombies.instances.end(),
        [](const auto& actor) { return !actor.removed && !actor.ragdoll; });
}
std::size_t traveling(const Scene& scene) {
    std::size_t count=0;
    for (std::size_t i=0; i<scene.zombies.instances.size(); ++i)
        if (scene.zombies.scenarioDestination(i)) ++count;
    return count;
}
glm::vec3 location(const MissionStatus& status,const std::string& name) {
    for (const auto& item : status.locations) if (item.label==name) return item.position;
    throw std::runtime_error("Missing campaign map label " + name);
}

// Follow only the authored polyline with steering, throttle and braking.
// This is an independent, dynamic check on both actual truck spawn poses.
void driveRoad(Scene& scene,bool reverse) {
    auto road=campaignConfig().road;
    if (reverse) std::reverse(road.begin(),road.end());
    std::vector<glm::vec2> guide;
    for (std::size_t i=1; i<road.size(); ++i) {
        const int steps=int(std::ceil(glm::distance(road[i-1],road[i])/.25f));
        for (int j=0; j<steps; ++j) guide.push_back(glm::mix(road[i-1],road[i],float(j)/steps));
    }
    guide.push_back(road.back());
    auto& cars=*scene.vehicles;
    viewer::PhysicsScene physics(scene.physics,*scene.collision,scene.model.boundsMin,scene.model.boundsMax);
    cars.setDriven(0,true);
    std::size_t nearest=0;
    bool stopped=false;
    for (int frame=0; frame<60*155; ++frame) {
        const auto pose=cars.pose(0).chassis;
        const auto p=xz(pose.center);
        const auto distance=[&](std::size_t k){return glm::length(guide[k]-p);};
        while (nearest+1<guide.size() && distance(nearest+1)<distance(nearest)) ++nearest;
        const auto speed=glm::dot(pose.rotation*glm::vec3(0,0,-1),cars.velocity(0));
        const auto delta=guide[std::min(nearest+24,guide.size()-1)]-p;
        const auto turn=glm::dot(glm::normalize(delta),xz(pose.rotation*glm::vec3(1,0,0)));
        const float remaining=distance(guide.size()-1);
        stopped |= remaining<6.f;
        const float target=std::clamp((remaining-4)*.5f,2.f,8.5f);
        const bool brake=stopped || speed>target+.58f || frame<120;
        cars.drive(0,brake?0.f:std::clamp(.17f+(target-speed)*.65f,0.f,1.f),stopped?0.f:turn*1.14f,brake);
        scene.physics->step(tickSeconds,[&](float dt) {
            cars.beforeStep(dt);
            viewer::prepareVehicleScene(cars,physics);
            physics.prepare(*scene.boxes);
        });
        if (stopped && glm::length(cars.velocity(0))<.08f) {
            check(remaining<15,"Truck failed to stop in the destination");
            cars.setDriven(0,false);
            return;
        }
        check(distance(nearest)<5.f,"Truck left the marked road");
    }
    throw std::runtime_error("Truck could not traverse the campaign road");
}

void walkEntrances(Scene& scene,const MissionStatus& status) {
    const auto& plan=scene.floorplans->resident().at(campaignConfig().church);
    std::size_t visited=0;
    for (const auto& mark : status.locations) if (mark.label=="Entrance") {
        std::size_t id=0;
        while (id<scene.doors->count() &&
            (!scene.doors->present(id) || scene.doors->panel(id).center!=mark.position)) ++id;
        check(id<scene.doors->count(),"Basilica marker does not identify a real door");
        const auto& panel=scene.doors->panel(id);
        const auto outside=panel.center+panel.outward*1.25f;
        const auto floor=scene.collision->walkingGroundAt(outside.x,outside.z,outside.y-2,outside.y);
        check(bool(floor),"Marked door has no outside support");
        scene.doors->setAngle(id,glm::radians(90.f));
        viewer::FPSController controller;
        controller.teleport({outside.x,floor->height+.05f,outside.z});
        viewer::FPSInput walk;
        walk.forward=1;
        walk.yawDegrees=glm::degrees(std::atan2(-panel.outward.z,-panel.outward.x));
        for (int i=0; i<60; ++i) controller.update(tickSeconds,walk,*scene.collision,false);
        const auto feet=controller.feet();
        check(plan.contains(xz(feet)) && glm::dot(panel.center-feet,panel.outward)>.55f,
            "The player cannot walk through a marked Basilica entrance");
        scene.doors->setAngle(id,0);
        ++visited;
    }
    check(visited==2,"Both street-level doors must be marked");
}

void definitionChecks(const std::filesystem::path& directory) {
    std::ifstream input(campaignConfigPath());
    const std::string original{std::istreambuf_iterator<char>(input),{}};
    const auto path=directory/"invalid-scenario.toml";
    const auto reject=[&](const std::string& old,const std::string& replacement) {
        auto source=original;
        source.replace(source.find(old),old.size(),replacement);
        { std::ofstream out(path); out<<source; check(bool(out),"Cannot write campaign fixture"); }
        try { (void)loadCampaignConfig(path); }
        catch (const std::runtime_error&) { return; }
        throw std::runtime_error("Campaign accepted invalid setting "+replacement);
    };
    reject("version = 1","version = 2");
    reject("actor_slots = 256","actor_slots = 42");
    reject("garrison_cap = 40","garrison_cap = 4");
    reject("first_ignition","sudden_ambush");
    reject("id = \"supply\"","id = \"escape\"");
    reject("charge_seconds = 18","charge_seconds = nan");
    reject("movement = \"idle\"","movement = \"travel\"");
    reject("release.bend","release.other");
    reject("last_seen_threshold","last_sean_threshold");
    reject("60.7, -244.1","60.7, true");
}

void checkTeamExtraction(CampaignSession& session,CampaignParticipant player) {
    player.feet=session.extraction();
    auto other=player;
    check(!session.update({}),"Empty team completed the escape");
    other.feet.z+=15.1f;
    check(!session.update({player,other}),"Extraction left a teammate outside the circle");
    other.feet=player.feet+glm::vec3(0,5.1f,0);
    check(!session.update({player,other}),"Extraction counted a teammate on another floor");
    other.feet=player.feet+glm::vec3(0,4.9f,14.9f);
    other.alive=false;
    check(!session.update({player,other}),"Extraction counted a dead teammate");
    other.alive=true;
    check(session.update({player,other}),"Two living players inside the checkpoint could not extract");
}

void truckSupport(const Scene& scene) {
    const auto& truck=scene.vehicles->config(0);
    const auto pose=scene.vehicles->pose(0);
    for (const auto& wheel:pose.wheels) {
        const auto hub=glm::vec3(wheel[3]);
        const float bottom=hub.y-truck.tireRadius;
        const auto support=scene.collision->groundAt(hub.x,hub.z,bottom-truck.suspension.droopTravel,
            bottom+truck.suspension.compressionTravel,true);
        check(bool(support),"Parked truck has a wheel outside suspension reach of the road");
    }
}

void retryTruck(CampaignSession& session,viewer::VehicleLayer& cars) {
    const auto start=cars.pose(0);
    cars.drive(0,-1,1,false);
    cars.beforeStep(tickSeconds);
    check(cars.powertrain(0).pendingGear<0,"Truck never started selecting reverse");
    auto damaged=cars.pose(0);
    damaged.damage.bits=2;
    damaged.water={.75f,true};
    damaged.brakeLights=true;
    cars.setPose(0,damaged,{3,0,0});
    session.prepare(1,1,false);
    const auto fresh=cars.pose(0);
    const auto engine=cars.powertrain(0);
    check(cars.count()==1 && fresh.chassis.center==start.chassis.center && cars.velocity(0)==glm::vec3(0) &&
        !fresh.damage.bits && !fresh.water.stalled && !fresh.water.fill && !fresh.brakeLights,
        "Retry did not restore the original supply truck");
    check(engine.gear==1 && engine.pendingGear==1 && !engine.shiftRemaining,
        "Retry carried the previous driver's reverse shift into the new truck");
    check(!cars.simulating(0) && cars.simulatedCars().empty(),"Retry left the parked truck in the active physics list");
}
}

void campaignEncounters(multiplayer::Scene& scene,const std::filesystem::path& directory,bool actualMap) {
    using namespace multiplayer;
    definitionChecks(directory);
    CampaignSession session(scene,"test-encounters");
    auto inventory=scene.initialInventory;
    auto weapons=scene.initialWeapons;
    std::vector<CampaignParticipant> team{{session.extraction(),true,&inventory,&weapons}};
    auto& survivor=team.front();
    const auto status=[&] {
        MissionStatus result;
        session.describe(result,survivor.feet,true);
        const auto bytes=encode(result);
        return std::get<MissionStatus>(decode(bytes.data(),bytes.size()));
    };
    const auto use=[&](MissionAction action) { session.interact(action,survivor.feet,true,inventory,weapons); };
    const auto wait=[&](int ticks) {
        for (int i=0; i<ticks; ++i) check(!session.update(team),"Campaign completed with missing objectives");
    };
    session.prepare(0,1,false);
    auto first=session.spawn(0);
    check(living(scene)==20 && !traveling(scene),"Solo escape deployment or staging changed");
    const auto* graph=scene.floorplans->navigationGraph(session.buildings().front());
    check(graph && graph->roomAt(first),"Escape did not start in a room");
    for (std::size_t i=0;i<4;++i) {
        const auto feet=glm::vec3(scene.zombies.instances[i].restRoot[3]);
        check(glm::distance(feet,first)>=4 && graph->roomAt(feet)!=graph->roomAt(first),"Unsafe starting room");
    }
    session.spawn(1); session.spawn(1);
    check(living(scene)==24 && scene.groundItems->count()==2,"Joining a running attempt replayed an encounter");
    survivor.feet={12.8f,0,-439.8f};
    wait(1);
    check(traveling(scene)==10,"Bend approach did not release its column");
    checkTeamExtraction(session,survivor);
    session.prepare(0,1,false);
    check(session.spawn(0)==first && !traveling(scene),"Retry changed the starting house or kept a released path");
    session.prepare(0,8,false);
    for (std::size_t slot=0; slot<maxPlayers; ++slot) {
        const auto start=session.spawn(slot);
        viewer::FPSController controller;
        check(controller.startFalling(start+glm::vec3(0,controller.eyeHeight(),0),*scene.collision) &&
            !scene.groundItems->nearby(start).empty(),"Late arrival lacks a safe capsule or reachable knife");
    }
    check(living(scene)==68,"Full team house or outdoor cap changed");
    session.prepare(1,8,false);
    check(living(scene)==52 && !traveling(scene),"Supply encounter caps changed");
    session.prepare(1,1,false);
    check(living(scene)==23 && !session.driver(0,1) && session.driver(0,0) && !session.driver(1,0),"Wrong ignition seat or supply count");
    truckSupport(scene);
    survivor.feet=session.spawn(0);
    use(MissionAction::TakeSupplies);
    check(scene.groundItems->count()==16,"A remote supply pickup was accepted");
    survivor.feet={-8,0,-138};
    wait(1);
    check(traveling(scene)==9,"The approach did not release the road crossing");
    std::vector<std::size_t> south;
    for (std::size_t i=0;i<scene.zombies.instances.size();++i)
        if (!scene.zombies.instances[i].removed && scene.zombies.instances[i].restRoot[3].z>=124) south.push_back(i);
    check(south.size()==10,"The southern group must already exist before ignition");
    scene.zombies.knockDown(south[0],{},viewer::SimulationClock::instance().seconds());
    scene.zombies.behaviors.create(south[1],0,glm::vec3(scene.zombies.instances[south[1]].restRoot[3])).state=viewer::ZombieState::chasing;
    survivor.feet=session.target();
    wait(120);
    check(!session.charged() && traveling(scene)==9,"A bystander started the truck");
    survivor.driving=true;
    wait(540);
    check(living(scene)==22 && traveling(scene)==17 && !scene.zombies.scenarioDestination(south[1]),
        "Ignition replaced a casualty, reset another route or interrupted a chase");
    survivor.driving=false;
    wait(600);
    check(!session.charged(),"Interrupted charge kept running");
    survivor.driving=true;
    const auto parked=scene.vehicles->pose(0);
    scene.vehicles->setPose(0,parked,{.4f,0,0});
    wait(600);
    check(!session.charged(),"Moving truck charged the decoy");
    auto outside=parked;
    outside.chassis.center.x+=10;
    for (auto& wheel:outside.wheels) wheel[3].x+=10;
    scene.vehicles->setPose(0,outside,{});
    wait(600);
    check(!session.charged(),"Parking away from the cache charged the decoy");
    scene.vehicles->setPose(0,parked,{});
    wait(539);
    check(!session.charged() && traveling(scene)==17,"The second ignition released the group again or granted early charge");
    wait(1);
    check(session.charged(),"Stationary driver failed to charge the decoy in 18 seconds");
    survivor.driving=false;
    retryTruck(session,*scene.vehicles);
    check(!session.charged() && !traveling(scene) && living(scene)==23,"Retry leaked the optional reward or previous actors");
    survivor.feet=location(status(),"Firearms");
    viewer::PlayerInventory noPack({inventory.storage().equipment,std::nullopt},{});
    session.interact(MissionAction::TakeSupplies,survivor.feet,true,noPack,weapons);
    check(scene.groundItems->count()==16 && noPack.items().empty(),"Rejected rack pickup consumed supplies");
    for (const auto* rack : {"Firearms","Ammunition","Grenades and knives"}) {
        survivor.feet=location(status(),rack);
        check(status().interaction==MissionAction::TakeSupplies,"Rack interaction unavailable");
        use(MissionAction::TakeSupplies);
        wait(1);
    }
    check(inventory.items().size()==16 && scene.groundItems->count()==0 && status().objective.find("16/16")!=std::string::npos,
        "Take what fits failed to count all independent items");
    survivor.feet=session.extraction();
    check(!session.update(team),"Returning all supplies without the truck completed the run");
    if (actualMap) {
        driveRoad(scene,false);
        check(session.update(team),"Returning a driven truck and all supplies did not complete the run");
    }

    session.prepare(2,8,true);
    for (std::size_t slot=0; slot<maxPlayers; ++slot) session.spawn(slot);
    check(living(scene)==72 && scene.groundItems->count()==24,"Full team Basilica deployment changed");
    session.prepare(2,1,true);
    survivor.feet=session.spawn(0);
    check(living(scene)==28 && !traveling(scene),"Solo garrison and reserve must be separate");
    truckSupport(scene);
    if (actualMap) walkEntrances(scene,status());
    const auto reserve=scene.zombies.instances[16].restRoot;
    const auto patrolOnRoad=[&] {
        const auto* destination=scene.zombies.scenarioDestination(16);
        return traveling(scene)==12 && destination && destination->z<92;
    };
    use(MissionAction::ArmDecoy);
    check(status().interaction!=MissionAction::TriggerDecoy,"Decoy armed outside the clearing");
    survivor.feet=location(status(),"Decoy clearing");
    use(MissionAction::ArmDecoy);
    survivor.feet=session.extraction();
    check(status().interaction==MissionAction::TriggerDecoy,"Remote activation unavailable after retreat");
    session.interact(MissionAction::TriggerDecoy,survivor.feet,false,inventory,weapons);
    survivor.feet=glm::vec3(scene.zombies.instances[0].restRoot[3]);
    wait(1);
    const auto* diverted=scene.zombies.scenarioDestination(16);
    check(traveling(scene)==12 && diverted && diverted->x<-370,"Accepted decoy lost to simultaneous entry");
    session.prepare(2,1,true);
    check(scene.zombies.instances[16].restRoot==reserve && !traveling(scene),"Diversion rerolled the reserve");
    survivor.feet=location(status(),"Decoy clearing");
    check(status().interaction==MissionAction::ArmDecoy,"Earned decoy disappeared on retry");
    session.interact(MissionAction::ArmDecoy,survivor.feet,false,inventory,weapons);
    check(status().interaction==MissionAction::ArmDecoy,"A seated player armed the decoy");
    use(MissionAction::ArmDecoy);
    check(status().interaction==MissionAction::TriggerDecoy,"Player could not arm the decoy on foot");
    survivor.feet=glm::vec3(scene.zombies.instances[0].restRoot[3]);
    wait(1);
    use(MissionAction::TriggerDecoy);
    wait(1);
    check(!status().interaction && patrolOnRoad(),"A late decoy diverted the patrol after Basilica entry");
    session.prepare(2,1,false);
    survivor.feet=glm::vec3(scene.zombies.instances[0].restRoot[3]);
    wait(1);
    check(patrolOnRoad(),"First entry failed to send patrol to return road");
    for (std::size_t i=0; i<13; ++i) scene.zombies.knockDown(i,{},viewer::SimulationClock::instance().seconds());
    survivor.feet=session.extraction();
    wait(1199);
    const auto early=status();
    check(std::none_of(early.locations.begin(),early.locations.end(),[](auto& p){return p.label=="Last seen";}),
        "Search areas appeared before the lull");
    wait(1);
    const auto area=location(status(),"Last seen");
    check(glm::distance(xz(area),xz(scene.zombies.instances[13].restRoot[3]))<6,"Last seen area misses the target");
    scene.zombies.knockDown(13,{},viewer::SimulationClock::instance().seconds());
    wait(1);
    const auto cleared=status();
    check(std::none_of(cleared.locations.begin(),cleared.locations.end(),[](auto& p){return p.label=="Last seen";}),
        "Defeated garrison member left a stale search area");
    wait(1199);
    const auto refreshed=status();
    check(std::count_if(refreshed.locations.begin(),refreshed.locations.end(),[](auto& p){return p.label=="Last seen";})==2,
        "Search areas did not refresh for the last two survivors");
    for (std::size_t i=14; i<16; ++i) scene.zombies.knockDown(i,{},viewer::SimulationClock::instance().seconds());
    if (actualMap) driveRoad(scene,true);
    check(living(scene)==12 && session.update(team),"Optional truck or road patrol blocked completion");
}
