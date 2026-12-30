#include "server/campaign_session.hpp"
#include "house_navigation.hpp"
#include "inventory_state.hpp"
#include "physics_scene.hpp"
#include "scenario_density.hpp"
#include "vehicle_player.hpp"
#include "simulation_clock.hpp"
#include "sleep_threat.hpp"
#include "zombie_navigation.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <utility>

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
    // Allow for the uphill return over the full 1.27 km, past the church turnoff.
    for (int frame=0; frame<60*200; ++frame) {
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
    std::string original{std::istreambuf_iterator<char>(input),{}};
    // Keep a small version 4 fixture for scaling and migration, independent
    // of the current level's counts, density files and repeating routes.
    const auto groups=original.find("[mission.zombies.");
    const auto next=original.find("[[mission]]",groups);
    original.replace(groups,next-groups,R"([mission.zombies.gardens]
count = 6
extra_per_survivor = 2
cap = 16
movement = "idle"
spawn = [-69, -531, -38, -497]

[mission.zombies.bend]
count = 10
extra_per_survivor = 2
cap = 20
movement = "travel"
spawn = [-40, -457, -21, -433]
destination = [37, -437, 57, -412]

)");
    const auto path=directory/"invalid-scenario.toml";
    const auto reject=[&](const std::string& old,const std::string& replacement) {
        auto source=original;
        source.replace(source.find(old),old.size(),replacement);
        { std::ofstream out(path); out<<source; check(bool(out),"Cannot write campaign fixture"); }
        try { (void)loadCampaignConfig(path); }
        catch (const std::runtime_error&) { return; }
        throw std::runtime_error("Campaign accepted invalid setting "+replacement);
    };
    reject("version = 7","version = 8");
    reject("version = 7","version = 6");
    reject("equipped_item = \"hunting_knife\"","equipped_item = \"pistol\"");
    reject("house_item = \"reference_axe\"","house_item = \"knife\"");
    reject("\"spray_beige\"","\"missing_paint\"");
    reject("\"spray_white\"","4");
    reject("\"spray_red\"","'spray_red','spray_red','spray_red','spray_red','spray_red','spray_red','spray_red'");
    reject("id = \"supply\"","id = \"supply\"\nrebuild_world = 1");
    auto rebuild=original;
    rebuild.insert(rebuild.find("id = \"supply\""),"rebuild_world = true\n");
    { std::ofstream out(path); out<<rebuild; }
    const auto fresh=loadCampaignConfig(path);
    check(fresh.missions[1].rebuildWorld && !fresh.missions[1].firstActor &&
        fresh.missions[2].firstActor==fresh.missions[1].actorSlots,"Rebuild must replace the population");
    auto empty=original;
    const auto firstGroup=empty.find("[mission.zombies.crossing]");
    empty.erase(firstGroup,empty.find("[[mission]]",firstGroup)-firstGroup);
    { std::ofstream out(path); out<<empty; }
    const auto additive=loadCampaignConfig(path);
    check(additive.missions[1].zombies.hordes.empty() && !additive.missions[1].rebuildWorld &&
        additive.missions[2].firstActor==additive.missions[0].actorSlots,
        "An omitted population must retain all earlier slots");
    for (const std::string key:{"debriefing","failure_debriefing"}) {
        const auto position=original.find("\n"+key+" = ");
        check(position!=std::string::npos,"Campaign fixture missing "+key);
        const auto start=position+1;
        const auto line=original.substr(start,original.find('\n',start)-start);
        reject(line,key+" = 123");
        reject(line,key+" = \""+std::string(241,'x')+"\"");
    }
    reject("pool_size = 50","pool_size = 7");
    reject("reverse_until = [-314.7, 95.7]","reverse_until = [0, 0]");
    const auto checkpoint=original.find("xz = ");
    reject(original.substr(checkpoint,original.find('\n',checkpoint)-checkpoint),"xz = [true, 0]");
    const auto removeLine=[&](const std::string& field) {
        const auto pos=original.find(field);
        original.erase(pos,original.find('\n',pos)-pos+1);
    };
    removeLine("house_item = ");
    removeLine("spray_cans = ");
    original.replace(original.find("equipped_item"),std::string("equipped_item").size(),"starting_item");
    const std::string currentVersion="version = 7";
    original.replace(original.find(currentVersion),currentVersion.size(),"version = 6");
    { std::ofstream out(path); out<<original; }
    const auto legacy=loadCampaignConfig(path);
    check(legacy.equippedItem.empty() && legacy.houseItem=="hunting_knife" && legacy.sprayCans.empty(),
        "Legacy starting houses must keep the knife on the floor");
    removeLine("pool_size = ");
    removeLine("reverse_until = ");
    removeLine("failure_debriefing = ");
    removeLine("debriefing = ");
    const auto supply=original.find("[mission.zombies.crossing]");
    original.replace(supply,original.find("[[mission]]",supply)-supply,
        "[mission.zombies.lookouts]\ncount = 4\nmovement = 'idle'\nspawn = [-450,-490,-425,-465]\n");
    original.replace(original.find("version = 6"),currentVersion.size(),"version = 4");
    reject("version = 4","version = 3");
    reject("movement = \"travel\"","movement = \"travel\"\nroute_mode = \"patrol\"");
    const auto slots="actor_slots = "+std::to_string(campaignConfig().slots);
    reject(slots,"actor_slots = 42");
    reject(slots,"actor_slots = "+std::to_string(maxOutdoorZombies+1));
    reject("garrison_cap = "+std::to_string(campaignConfig().garrison.cap),"garrison_cap = 4");
    reject("cap = 16","cap = 5");
    reject("id = \"supply\"","id = \"escape\"");
    reject("last_seen_delay_seconds = 20","last_seen_delay_seconds = nan");
    reject("extra_per_survivor = 2","extra_per_survivor = -1");
    reject("movement = \"idle\"","movement = \"travel\"");
    reject("movement = \"travel\"","movement = \"idle\"");
    reject("spawn = [-40, -457, -21, -433]","");
    reject("destination = [37, -437, 57, -412]","");
    reject("movement = \"idle\"","movement = \"idle\"\ndestination_density = 'goal.png'");
    reject("movement = \"idle\"","movement = \"idle\"\nspawn_density = '/absolute.png'");
    reject("extra_per_survivor = 2","[mission.scaling.gardens]\nextra_per_survivor = 2");
    reject("extra_per_survivor = 2\ncap = 16","extra_per_survivor = 2");
    reject("cap = 16","cap = 16\nunknown = 1");
    reject("last_seen_threshold","last_sean_threshold");
    auto fixed=original;
    const std::string scaling="extra_per_survivor = 2\ncap = 16";
    fixed.erase(fixed.find(scaling),scaling.size());
    { std::ofstream out(path); out<<fixed; check(bool(out),"Cannot write fixed campaign fixture"); }
    const auto config=loadCampaignConfig(path);
    check(config.missions[0].debriefing.empty() && config.missions[0].failureDebriefing.empty() &&
          !config.missions[1].debriefing.empty() && !config.missions[1].failureDebriefing.empty(),
        "A missing legacy debriefing affected the following mission");
    check(!config.housePoolSize && config.basilicaRoad==std::vector<glm::vec2>(config.road.rbegin(),config.road.rend()),
        "Legacy definitions must retain the full reverse route and unbounded house pool");
    check(config.missions[0].zombies.count(8)==26,"A fixed campaign group must retain its authored population");
    auto patrol = original;
    const std::string version = "version = 4", bend = "destination = [37, -437, 57, -412]";
    patrol.replace(patrol.find(version), version.size(), "version = 5");
    patrol.replace(patrol.find(bend), bend.size(),
        "destinations = [[37,-437,57,-412],[60,-435,70,-412]]\nroute_mode = 'patrol'");
    { std::ofstream out(path); out<<patrol; check(bool(out),"Cannot write patrol campaign fixture"); }
    const auto routes = loadCampaignConfig(path);
    const auto& group = routes.missions[0].zombies.hordes.front();
    check(group.name == "bend" && group.destinations.size() == 2 && group.routeMode == viewer::ZombieRouteMode::patrol,
        "Campaign lost the ordered bend patrol");

    auto weighted=original;
    const std::string spawn="spawn = [-40, -457, -21, -433]";
    weighted.replace(weighted.find(spawn),spawn.size(),"spawn_density = 'woods.png'");
    weighted.replace(weighted.find(bend),bend.size(),"destination_density = 'area/road.png'");
    weighted+="\nspawn_density = 'area/road.png'\ndestination_density = 'later.png'\n";
    { std::ofstream out(path); out<<weighted; check(bool(out),"Cannot write density campaign fixture"); }
    const auto maps=loadCampaignConfig(path);
    const auto& walker=maps.missions[0].zombies.hordes.front();
    check(!walker.spawn && !walker.destination && walker.spawnDensity==directory/"woods.png" &&
        walker.destinationDensity==directory/"area/road.png","Unbounded campaign densities lost their relative paths");
    check(maps.densityImages()==std::vector<std::filesystem::path>{
        directory/"woods.png",directory/"area/road.png",directory/"later.png"},
        "Campaign fingerprint inputs must cover all missions and both endpoints once");
}

// Compare both placements and first destinations on retry. The slots
// reserved for all starting houses precede the outdoor population.
using EscapeLayout = std::vector<std::pair<glm::mat4,std::optional<glm::vec3>>>;
EscapeLayout escapeLayout(const Scene& scene,bool actualMap) {
    const auto& config=campaignConfig();
    const auto& zombies=scene.zombies;
    const CampaignBounds level{scene.model.boundsMin.x,scene.model.boundsMin.z,
                               scene.model.boundsMax.x,scene.model.boundsMax.z};
    std::size_t id=maxPlayers*config.perHouse;
    EscapeLayout layout;
    for (const auto& group : config.missions[0].zombies.hordes) {
        std::optional<viewer::ScenarioDensity> starts,goals;
        if (!group.spawnDensity.empty()) starts.emplace(group.spawnDensity,group.spawn.value_or(level));
        if (!group.destinationDensity.empty()) goals.emplace(group.destinationDensity,group.destination.value_or(level));
        for (std::size_t i=0;i<group.count;++i,++id) {
            const auto& actor=zombies.instances.at(id);
            const auto feet=glm::vec3(actor.restRoot[3]);
            check(!actor.removed && glm::distance(xz(feet),config.checkpoint)>=config.safeDistance,
                "Outdoor actor missing or inside checkpoint clearance");
            check(!starts || starts->allows(xz(feet)),"Campaign spawn escaped its density map");
            const auto* goal=zombies.scenarioDestination(id);
            check(bool(goal)==(group.movement==viewer::ZombieScenarioMovement::travel),"Unexpected campaign movement");
            check(!goals || (goal && goals->allows(xz(*goal))),"Campaign goal escaped its density map");
            if (actualMap && group.name=="submerged")
                check(scene.collision->water().immersion(feet)>1.7f,"Lakebed zombie's eyes are above water");
            layout.emplace_back(actor.restRoot,goal ? std::optional(*goal) : std::nullopt);
        }
    }
    return layout;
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
    session.prepare(1,1);
    const auto fresh=cars.pose(0);
    const auto engine=cars.powertrain(0);
    check(cars.count()==1 && fresh.chassis.center==start.chassis.center && cars.velocity(0)==glm::vec3(0) &&
        !fresh.damage.bits && !fresh.water.stalled && !fresh.water.fill && !fresh.brakeLights,
        "Retry did not restore the original supply truck");
    check(engine.gear==1 && engine.pendingGear==1 && !engine.shiftRemaining,
        "Retry carried the previous driver's reverse shift into the new truck");
    check(!cars.simulating(0) && cars.simulatedCars().empty(),"Retry left the parked truck in the active physics list");
}

void settleCrates(Scene& scene) {
    viewer::PhysicsScene physics(scene.physics,*scene.collision,scene.model.boundsMin,scene.model.boundsMax);
    for (int tick=0;tick<150;++tick)
        scene.physics->step(tickSeconds,[&](float) { scene.groundItems->prepare(physics); });
}

void checkCrates(Scene& scene,const MissionStatus& status) {
    const auto initial=scene.groundItems->poses();
    settleCrates(scene);
    const auto poses=scene.groundItems->poses();
    int covered=0,beside=0;
    for (const auto* name:{"Firearms","Ammunition","Grenades and knives"}) {
        const auto marker=location(status,name);
        const auto crate=std::find_if(poses.begin(),poses.end(),[&](const auto& pose) {
            return pose.entry.item.inventory().model.parts.size()==5 && glm::distance(pose.body.center,marker)<.1f;
        });
        check(crate!=poses.end(),"Supply marker has no five-panel crate");
        const auto& body=crate->body;
        const auto half=body.halfExtents;
        check(half.x<=.5f && half.y<=.2f && half.z<=.35f,"Supply box is oversized");
        int contents=0,lids=0;
        for (const auto& pose:poses) {
            const auto local=glm::inverse(body.rotation)*(pose.body.center-body.center);
            if (pose.entry.item.hasTag("furniture")) {
                if (pose.entry.item.inventory().model.parts.size()!=1) continue;
                const auto offset=glm::length(xz(local));
                if (offset>1.4f) continue;
                ++lids;
                if (offset>.7f && local.y<0) ++beside;
                else if (offset>.05f && offset<.35f && std::abs(local.y-half.y)<.05f) ++covered;
                continue;
            }
            if (std::abs(local.x)>half.x || std::abs(local.z)>half.z) continue;
            const auto start=std::find_if(initial.begin(),initial.end(),[&](const auto& item) {
                return item.entry.id==pose.entry.id;
            });
            check(start!=initial.end() && start->body.center.y>marker.y+half.y,
                "Supplies must fall into the box from above");
            check(local.y>-half.y+.02f && local.y<half.y,"Supply failed to settle inside the box");
            ++contents;
        }
        check(lids==1 && contents==(std::string(name)=="Grenades and knives"?4:6),"Crate lost its lid or cargo");
    }
    check(covered==2 && beside==1,"Expected two loose lids askew and one on the ground");
}

bool takeItem(Scene& scene,const viewer::GroundItem& item,viewer::PlayerInventory& inventory,
              viewer::Weapons& weapons,glm::vec3 feet) {
    for (const auto& [reference,container]:inventory.layout())
        for (int y=0;y<container.grid.height;++y)
            for (int x=0;x<container.grid.width;++x)
                if (scene.groundItems->take(item.id,inventory,weapons,{reference,x,y,0},feet)) return true;
    return false;
}
}

void campaignEncounters(multiplayer::Scene& scene,const std::filesystem::path& directory,bool actualMap) {
    using namespace multiplayer;
    definitionChecks(directory);
    CampaignSession session(scene,CampaignRun{"test-encounters","Encounters"});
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
    const auto wait=[&](int ticks) {
        for (int i=0; i<ticks; ++i) check(!session.update(team),"Campaign completed with missing objectives");
    };
    session.prepare(0,1);
    const auto first=session.spawn(0,true).feet;
    const auto& config=campaignConfig();
    const auto hq=session.extraction();
    check(config.housePoolSize==50 && config.separation==180 && hq==location(status(),"Extraction") &&
        xz(hq)==config.checkpoint && session.target()==hq,"Escape pool or extraction location changed");
    const auto layout=escapeLayout(scene,actualMap);
    constexpr std::size_t outdoors=4996, walkers=1500;
    check(layout.size()==outdoors && living(scene)==5000 && traveling(scene)==walkers,
        "Solo escape lost outdoor groups, house residents or traveling columns");
    const auto* graph=scene.floorplans->navigationGraph(session.buildings().front());
    check(graph && graph->roomAt(first),"Escape did not start in a room");
    for (std::size_t i=0;i<4;++i) {
        const auto feet=glm::vec3(scene.zombies.instances[i].restRoot[3]);
        check(glm::distance(feet,first)>=4 && graph->roomAt(feet)!=graph->roomAt(first),"Unsafe starting room");
    }
    session.spawn(1,true);
    const auto issued=session.lastItemId();
    check(!session.spawn(1,false).equipped && session.lastItemId()==issued &&
        living(scene)==outdoors+8 && traveling(scene)==walkers && scene.groundItems->count()==4,
        "Joining a running attempt replayed an encounter");
    checkTeamExtraction(session,survivor);
    // On the published map these casualties leave a gap that fits only
    // the first leg of the first Supply run trail patrol.
    const auto* navigation=scene.zombies.navigation();
    const auto firstPatrol=maxPlayers*config.perHouse;
    const auto retained=navigation->pathFor(firstPatrol);
    constexpr std::array<std::size_t,5> casualties{1,3,11,13,15};
    for (auto offset : casualties)
        check(scene.zombies.knockDown(firstPatrol+offset,{},viewer::SimulationClock::instance().seconds()),
              "Could not retire an escape patrol member");
    CampaignCheckpoint escaped;
    session.capture(escaped);
    escaped.deployedCount=escaped.issued=0;
    const auto searches=navigation->stats().requests;
    session.prepare(1,1,&escaped,true);
    const auto supply=config.missions[1].firstActor;
    check(retained && navigation->pathFor(firstPatrol)==retained &&
          living(scene)==outdoors+8-casualties.size()+23 && navigation->stats().requests==searches+25,
          "Live supply deployment lost a surviving patrol or replanned old routes");
    for (std::size_t id=supply+17;id<supply+23;++id)
        check(navigation->pathFor(id),"Missing trail patrol after live supply deployment");
    session.prepare(0,1);
    check(session.spawn(0,true).feet==first && traveling(scene)==walkers && escapeLayout(scene,actualMap)==layout,
        "Retry changed the starting house, weighted layout or moving columns");
    session.prepare(0,8);
    std::vector<glm::vec2> starts;
    for (std::size_t slot=0; slot<maxPlayers; ++slot) {
        const auto start=session.spawn(slot,true).feet;
        for (auto other:starts)
            check(glm::distance(xz(start),other)<=180,"A late arrival spawned outside the team cluster");
        for (const auto& [pose,goal]:layout) if (!goal)
            check(glm::distance(xz(start),xz(pose[3]))>=25,"Stationary crowd surrounded a reserved start");
        starts.push_back(xz(start));
        viewer::FPSController controller;
        check(controller.startFalling(start+glm::vec3(0,controller.eyeHeight(),0),*scene.collision) &&
            !scene.groundItems->nearby(start).empty(),"Late arrival lacks a safe capsule or reachable axe");
    }
    check(living(scene)==outdoors+32 && traveling(scene)==walkers && escapeLayout(scene,actualMap)==layout,
        "House slots or team-independent outdoor population changed");
    session.prepare(1,8);
    check(location(status(),"Field HQ")==hq && config.road.front()==xz(session.target()) &&
        config.road.back()==xz(hq),"Supply route must lead from the missing truck to the original extraction");
    for (std::size_t slot=0; slot<maxPlayers; ++slot)
        check(glm::distance(session.spawn(slot,false).feet,hq)<config.radius,"Supply team did not start at field HQ");
    check(living(scene)==52 && traveling(scene)==44,"Supply encounter caps changed");
    session.prepare(1,1);
    check(living(scene)==23 && traveling(scene)==19,"All supply patrols must depart at deployment");
    truckSupport(scene);
    survivor.feet=session.spawn(0,false).feet;
    check(scene.groundItems->count()==22 && scene.groundItems->nearby(survivor.feet).empty(),
        "Supplies should be at the truck, beyond reach from HQ");
    check(location(status(),"Kei truck")==scene.vehicles->pose(0).chassis.center &&
        location(status(),"Supply cache")==session.target(),"Incorrect truck or supply cache marker");
    retryTruck(session,*scene.vehicles);
    check(traveling(scene)==19 && living(scene)==23,"Retry failed to restore supply patrols");
    checkCrates(scene,status());
    const auto besideCrate=[&](const char* name) {
        const auto p=location(status(),name)+glm::vec3(0,0,1);
        const auto floor=scene.collision->groundAt(p.x,p.z,p.y-2,p.y+1,true);
        check(bool(floor),"Missing supply crate footing");
        return glm::vec3(p.x,floor->height+.04f,p.z);
    };
    for (const auto* rack : {"Firearms","Ammunition","Grenades and knives"}) {
        survivor.feet=besideCrate(rack);
        const auto center=location(status(),rack);
        check(status().hint.find(rack)!=std::string::npos,"Missing nearby supply list");
        for (const auto& entry:scene.groundItems->poses()) {
            if (entry.entry.item.hasTag("furniture") || glm::distance(entry.body.center,center)>1.f) continue;
            const auto before=scene.groundItems->count();
            check(takeItem(scene,entry.entry,inventory,weapons,survivor.feet) &&
                scene.groundItems->count()==before-1,"Individual pickup failed or took extra items");
            wait(1);
        }
        const auto progress=status();
        check(std::none_of(progress.locations.begin(),progress.locations.end(),[&](const auto& marker) {
            return marker.label==rack;
        }),"An emptied crate continued to offer supplies");
        if (std::string(rack)=="Firearms") {
            CampaignCheckpoint held;
            session.capture(held);
            held.ground=captureAllGround(*scene.groundItems);
            check(held.collected==63 && held.ground.size()==16,"Incorrect saved firearm tags or crate count");
            const auto ammo=location(status(),"Ammunition");
            const auto shifted=ammo+glm::vec3(.5f,0,0);
            for (auto& entry:held.ground)
                if (entry.prototype=="supply_ammo_crate" && glm::distance(entry.center,ammo)<.1f)
                    entry.center=shifted;
            session.prepare(1,1,&held);
            check(scene.groundItems->count()==16,"Reload duplicated a crate or its contents");
            check(glm::distance(location(status(),"Ammunition"),shifted)<.01f,"Marker ignored the saved crate position");
            // A player can remove every lid and still leave a resumable cache.
            held.ground.erase(std::remove_if(held.ground.begin(),held.ground.end(),[](const auto& entry) {
                return entry.prototype.find("_crate_lid")!=std::string::npos;
            }),held.ground.end());
            session.prepare(1,1,&held);
            check(scene.groundItems->count()==13 && glm::distance(location(status(),"Ammunition"),shifted)<.01f,
                  "Restoring catalog crates replaced removed lids or moved the cache");
            // Pre-crate checkpoints stored the remaining ten items loose on the shoulder.
            held.ground.erase(std::remove_if(held.ground.begin(),held.ground.end(),[](const auto& entry) {
                return entry.prototype.find("_crate")!=std::string::npos;
            }),held.ground.end());
            for (auto& entry:held.ground) entry.center.y-=.05f;
            session.prepare(1,1,&held);
            check(scene.groundItems->count()==16,"Upgrading a loose cache reissued weapons");
            for (const auto& entry:held.ground) {
                const auto item=scene.groundItems->rootBody(entry.id);
                check(item && item->pose.center.y>entry.center.y+.1f,"Loose supplies were left beneath a crate");
            }
            settleCrates(scene);
        }
    }
    check(inventory.items().size()==16 && scene.groundItems->count()==6 && status().objective.find("16/16")!=std::string::npos,
        "Individual pickups failed to count all supplies");
    check(status().hint.find("back to field HQ")!=std::string::npos,
        "Collecting the last supply should immediately direct the team home");
    survivor.feet=session.extraction();
    check(!session.update(team),"Returning all supplies without the truck completed the run");
    if (actualMap) {
        driveRoad(scene,false);
        check(session.update(team),"Returning a driven truck and all supplies did not complete the run");
    }

    constexpr std::array<std::size_t,maxPlayers> garrison{32,44,56,68,80,80,80,80};
    for (std::size_t players=2; players<=maxPlayers; ++players) {
        session.prepare(2,players);
        check(living(scene)==garrison[players-1]+traveling(scene),"Basilica garrison scaled incorrectly");
    }
    check(location(status(),"Field HQ")==hq && glm::distance(scene.vehicles->pose(0).chassis.center,hq)<2,
        "Recovered truck or Basilica deployment lost the original extraction");
    const auto& approach=config.basilicaRoad;
    check(approach.size()>1 && approach.size()<config.road.size() &&
        std::equal(approach.begin(),approach.end(),config.road.rbegin()) &&
        glm::distance(approach.back(),xz(session.target()))<110,"Basilica guidance must stop by the church");
    for (std::size_t slot=0; slot<maxPlayers; ++slot)
        check(glm::distance(session.spawn(slot,false).feet,hq)<config.radius,"Basilica team did not start at field HQ");
    check(traveling(scene)==32 && scene.groundItems->count()==24,"Full team Basilica deployment changed");
    session.prepare(2,1);
    survivor.feet=session.spawn(0,false).feet;
    constexpr auto soloGarrison=garrison.front();
    constexpr std::size_t soloPatrol=12;
    check(living(scene)==soloGarrison+soloPatrol && traveling(scene)==soloPatrol,"Solo garrison and reserve must be separate");
    truckSupport(scene);
    if (actualMap) walkEntrances(scene,status());
    const auto patrolLayout=[&] {
        std::vector<std::pair<glm::mat4,glm::vec3>> layout;
        for (std::size_t id=soloGarrison; id<soloGarrison+soloPatrol; ++id) {
            const auto* goal=scene.zombies.scenarioDestination(id);
            check(goal && goal->z<92,"Every patrol member must start toward the road at deployment");
            for (const auto& member : layout)
                check(glm::distance(xz(member.second),xz(*goal))>=.6f,"Patrol destinations overlap");
            layout.emplace_back(scene.zombies.instances[id].restRoot,*goal);
        }
        return layout;
    };
    const auto patrol=patrolLayout();
    const auto start=glm::vec3(patrol.front().first[3]);
    std::vector<std::size_t> nearby;
    check(viewer::sleepThreatNearby(&scene.zombies,start,nearby) &&
        !viewer::sleepThreatNearby(&scene.zombies,survivor.feet,nearby),
        "The deployed patrol must count as a sleep threat only nearby");
    scene.zombies.setSleepTravel(true,*scene.collision);
    for (int i=0; i<60; ++i) {
        viewer::SimulationClock::instance().advance(tickSeconds);
        scene.zombies.updateBehavior(tickSeconds,viewer::ZombiePlayer{survivor.feet},*scene.collision);
    }
    scene.zombies.setSleepTravel(false,*scene.collision);
    check(glm::distance(xz(start),xz(scene.zombies.instances[soloGarrison].restRoot[3]))>.1f,
        "The patrol did not move while the team slept at the checkpoint");
    session.prepare(2,1);
    check(patrolLayout()==patrol,"Retry changed the patrol's starting points or destinations");
    constexpr auto firstOfLastThree=soloGarrison-3;
    for (std::size_t i=0; i<firstOfLastThree; ++i) scene.zombies.knockDown(i,{},viewer::SimulationClock::instance().seconds());
    survivor.feet=session.extraction();
    wait(1199);
    const auto early=status();
    check(std::none_of(early.locations.begin(),early.locations.end(),[](auto& p){return p.label=="Last seen";}),
        "Search areas appeared before the lull");
    wait(1);
    const auto area=location(status(),"Last seen");
    check(glm::distance(xz(area),xz(scene.zombies.instances[firstOfLastThree].restRoot[3]))<6,"Last seen area misses the target");
    scene.zombies.knockDown(firstOfLastThree,{},viewer::SimulationClock::instance().seconds());
    wait(1);
    const auto cleared=status();
    check(std::none_of(cleared.locations.begin(),cleared.locations.end(),[](auto& p){return p.label=="Last seen";}),
        "Defeated garrison member left a stale search area");
    wait(1199);
    const auto refreshed=status();
    check(std::count_if(refreshed.locations.begin(),refreshed.locations.end(),[](auto& p){return p.label=="Last seen";})==2,
        "Search areas did not refresh for the last two survivors");
    for (std::size_t i=firstOfLastThree+1; i<soloGarrison; ++i)
        scene.zombies.knockDown(i,{},viewer::SimulationClock::instance().seconds());
    if (actualMap) driveRoad(scene,true);
    check(living(scene)==soloPatrol && session.update(team),"Optional truck or road patrol blocked completion");
}
