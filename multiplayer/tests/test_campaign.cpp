#include "campaign.hpp"
#include "zombie_navigation.hpp"
#include "server/world.hpp"
#include "session_settings.hpp"
#include "simulation_clock.hpp"
#include "weather.hpp"
#include "window_layer.hpp"
#include "model_merge.hpp"
#include "building_footprints.hpp"
#include "house_navigation.hpp"
#include "inventory_state.hpp"
#include "inventory/pickup_placement.hpp"
#include "action_selection.hpp"
#include "client/prediction.hpp"
#include "client/snapshots.hpp"
#include "client/host_setup.hpp"
#include "vehicle_access_fixture.hpp"
#include "player_fall_pose.hpp"
#include "player_seated.hpp"
#include "resources.hpp"
#include "json.hpp"
#include "../../tests/house_fixture.hpp"
#include "../../tests/navmesh_fixture.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

void campaignEncounters(multiplayer::Scene&,const std::filesystem::path&,bool actualMap);
namespace {
using namespace multiplayer;
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F action) {
    bool failed=false; try { action(); } catch (const std::exception&) { failed=true; }
    require(failed,"Invalid campaign input accepted");
}
void checkpointVersions() {
    for (unsigned version=1;version<=checkpointVersion+1;++version) {
        if (version==checkpointVersion) continue;
        auto invalid=encodeCheckpoint({});
        invalid[0]=version;
        rejects([&] { decodeCheckpoint(invalid); });
    }
}
void checkpointWindows() {
    CampaignCheckpoint state;
    constexpr std::uint32_t impactTick=1810*60;
    state.windows={{5,6000},{4,1200,3700,91,157,true,impactTick}};
    auto encoded=encodeCheckpoint(state);
    require(state.windows.back().breakTick==impactTick,"Saving stopped a live window break");
    state.windows.back().breakTick=0;
    require(encoded==encodeCheckpoint(state),"Campaign saved a session-relative glass break tick");

    // Reproduce an existing checkpoint. The final window tick precedes four
    // empty lists (doors, boxes, furnished buildings and furnished apartments).
    const auto offset=encoded.size()-5*sizeof(std::uint32_t);
    for (unsigned i=0;i<sizeof(impactTick);++i)
        encoded.at(offset+i)=static_cast<std::uint8_t>(impactTick>>(8*i));
    const auto restored=decodeCheckpoint(encoded);
    const auto& pane=restored.windows.at(1);
    require(pane.breakTick==0 && pane.id==4 && pane.angle==1200 && pane.breakAngle==3700 &&
            pane.u==91 && pane.v==157 && pane.outward && restored.windows.at(0).angle==6000,
            "Restored glass must be settled with the original impact and hinge angles");

    state.windows.front().breakTick=impactTick;
    rejects([&] { encodeCheckpoint(state); }); // An intact pane cannot have a break tick.
}
void checkpointHealth() {
    // Both records have identical float scores. Only the first is lethal.
    CampaignCheckpoint state;
    for (const std::string key:{"lost","alive"}) {
        auto& health=state.operators[key].health;
        health.addInjury({viewer::InjuryBodyPart::LeftHand,viewer::InjuryType::Bruise,.1});
        health.addInjury({viewer::InjuryBodyPart::None,viewer::InjuryType::BloodLoss,
                          key=="lost" ? .9 : .9-1e-9});
    }
    // Rounding can also go the other way and erase the last bit of health.
    auto& survivor=state.operators["survivor"].health;
    survivor.addInjury({viewer::InjuryBodyPart::None,viewer::InjuryType::BloodLoss,1.-1e-9});
    const auto copy=decodeCheckpoint(encodeCheckpoint(state));
    const auto tiny=state.operators.at("alive").health.health();
    require(copy.operators.at("lost").health.health()==0 && tiny>0 &&
        copy.operators.at("alive").health.health()==tiny && survivor.health()>0 &&
        copy.operators.at("survivor").health.health()==survivor.health(),"A checkpoint changed the lethal threshold");
}
nlohmann::json runHeader(const std::string& id,const std::string& name) {
    return {{"schema","godollo.campaign-run"},{"version",4},{"campaign","mariabesnyo"},
        {"id",id},{"name",name},{"completed",0},{"archived",false},{"single_player",false},
        {"last_played",0},{"last_item_id",0},{"checkpoint_version",checkpointVersion},
        {"state_bytes",0},{"baseline_bytes",0}};
}
void saveManagement(const std::filesystem::path& base) {
    const auto directory=base/("management-"+std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
    CampaignSaves saves(directory/"runs");
    const auto first=saves.create("Friday friends"), other=saves.create("Friday friends");
    require(first.id!=other.id && first.lastPlayed==0 && !first.archived && !first.singlePlayer,
        "New runs must be independent and remain unplayed until launch");
    const auto milliseconds=[] { return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count(); };
    const auto before=milliseconds();
    auto updated=saves.played(first.id,true);
    require(updated.lastPlayed>=before && updated.lastPlayed<=milliseconds() && updated.singlePlayer,
        "Launching did not record the time and session mode");
    const auto played=updated.lastPlayed;
    updated=saves.rename(first.id,"Solo <&> run");
    require(updated.id==first.id && updated.name=="Solo <&> run" && updated.lastPlayed==played && updated.singlePlayer &&
        saves.read(other.id).name==other.name,"Renaming changed run identity, metadata or another run");
    rejects([&] { saves.rename(first.id,""); });
    require(saves.read(first.id).name==updated.name,"Invalid rename damaged the original save");
    rejects([&] { saves.checkpoint(updated,{0xff},{},false); });
    rejects([&] { saves.checkpoint(updated,{},{0xff},false); });
    require(saves.read(first.id).checkpoint.empty() && saves.read(first.id).baseline.empty(),
        "Invalid checkpoint replaced the original save");
    const auto stale=updated;
    saves.recordItems(updated,42);
    rejects([&] { saves.checkpoint(stale,{},{},false); });
    rejects([&] { saves.recordItems(updated,41); });
    rejects([&] { saves.checkpoint(updated,{},{},false,41); });
    require(saves.read(first.id).lastItemId==42 && saves.read(other.id).lastItemId==0,
            "An old save rewound item IDs or counters leaked between runs");
    updated=saves.complete(first.id,0);
    require(updated.completed==1 && updated.singlePlayer && updated.lastPlayed>=played && saves.read(other.id).completed==0,
        "Mission checkpoint lost launch metadata or changed another run");
    updated=saves.setArchived(first.id,true);
    require(updated.archived && updated.completed==1 && updated.singlePlayer,"Archiving changed run progress or mode");
    rejects([&] { saves.played(first.id,false); });
    const auto all=saves.list();
    require(all.size()==2 && all.front().id==first.id && all.front().archived,
        "Save listing must include archived runs and order by recent play");
    updated=saves.setArchived(first.id,false);
    require(!updated.archived && updated.completed==1,"Restoring an archived run reset its checkpoint");
    saves.remove(first.id);
    rejects([&] { saves.read(first.id); });
    rejects([&] { saves.remove("../outside"); });
    require(saves.read(other.id).name==other.name && saves.list().size()==1,"Deleting a run affected another run");

    const auto old=saves.create("Other group");
    CampaignCheckpoint field,reset;
    field.fingerprint=reset.fingerprint="fixture";
    field.elapsedTicks=54321;
    reset.elapsedTicks=123;
    saves.checkpoint(old,encodeCheckpoint(field),encodeCheckpoint(reset),false);
    const auto roundTrip=saves.rename(old.id,"Renamed while held");
    require(decodeCheckpoint(roundTrip.checkpoint).elapsedTicks==field.elapsedTicks &&
            decodeCheckpoint(roundTrip.baseline).elapsedTicks==reset.elapsedTicks,
        "Editing the header changed the saved world or reset point");
    const auto legacyFile=directory/"runs/legacy.json";
    std::ofstream(legacyFile) << R"({"schema":"godollo.campaign-run","version":3})";
    auto header=runHeader("invalid","Invalid save");
    const auto writeInvalid=[&] {
        std::ofstream(directory/"runs/invalid.run",std::ios::binary) << header.dump() << '\n';
        rejects([&] { saves.read("invalid"); });
    };
    header["version"]=3; writeInvalid();
    header["version"]=4;
    header["checkpoint_version"]=checkpointVersion-1; writeInvalid();
    header["checkpoint_version"]=checkpointVersion;
    for (const auto& invalid:std::vector<nlohmann::json>{-1,1.5,"yesterday",UINT64_MAX}) {
        header["last_played"]=invalid; writeInvalid();
    }
    header.erase("last_played"); writeInvalid();
    header["last_played"]=0;
    header["state_bytes"]=10; writeInvalid();
    std::size_t skipped=0;
    require(saves.list(&skipped).size()==2 && skipped==2 && std::filesystem::exists(legacyFile),
        "Unsupported or truncated saves hid valid runs or were overwritten");
    rejects([&] { saves.read("legacy"); });

    const auto orderedDirectory=directory/"ordering";
    std::filesystem::create_directories(orderedDirectory);
    const auto orderedFixture=[&](const char* id,const char* name,int lastPlayed) {
        auto data=runHeader(id,name); data["last_played"]=lastPlayed;
        std::ofstream output(orderedDirectory/(std::string(id)+".run"),std::ios::binary);
        output << data.dump() << '\n';
        require(bool(output),"Cannot write ordered-save fixture");
    };
    orderedFixture("z","Alpha",50); orderedFixture("b","Zeta",40);
    orderedFixture("a","Zeta",40); orderedFixture("c","Alpha",40); orderedFixture("old","Old",0);
    const auto ordered=CampaignSaves(orderedDirectory).list();
    require(ordered.size()==5 && ordered[0].id=="z" && ordered[1].id=="c" && ordered[2].id=="a" &&
        ordered[3].id=="b" && ordered[4].id=="old","Recent-run sorting or name/ID tie breaking is unstable");

    std::filesystem::create_directories(directory/"mariabesnyo");
    { std::ofstream map(directory/"mariabesnyo/mariabesnyo.glb"); map << "Installed map path fixture"; }
    Options defaults; defaults.map=directory/"map.glb";
    rejects([&] { auto missing=defaults; configureCampaign(missing); });
    { std::ofstream mesh(directory/"mariabesnyo/mariabesnyo.navmesh"); mesh << "Installed navigation path fixture"; }
    HostSetup setup(defaults,{}); setup.campaignDirectory=directory/"runs"; setup.campaignRun=other.id;
    for (std::size_t i=0;i<setup.scenarios().size();++i)
        if (setup.scenarios()[i].category==HostScenarioCategory::Campaign) setup.selectScenario(i);
    saves.setArchived(other.id,true);
    rejects([&] { setup.options(true); });
    require(saves.read(other.id).lastPlayed==0,"Rejected archived launch changed last-played metadata");
    saves.setArchived(other.id,false);
    auto launch=setup.options(true);
    require(launch.campaignRun==other.id && saves.read(other.id).singlePlayer && saves.read(other.id).lastPlayed>0,
        "Continuing a run did not persist single-player launch metadata");
    setup.options(false);
    require(!saves.read(other.id).singlePlayer,"Hosting did not update the run's latest launch mode");
    const auto earlier=saves.played(old.id,true);
    const auto latest=CampaignSaves(directory/"runs").played(other.id,false);
    require(latest.lastPlayed>earlier.lastPlayed && saves.list().front().id==other.id,
        "Rapid launches through different save objects did not retain the most recently played run");
    setup.campaignRun.clear(); setup.campaignName="New hosted run";
    launch=setup.options(false);
    const auto created=saves.read(launch.campaignRun);
    require(created.name=="New hosted run" && created.lastPlayed>0 && !created.singlePlayer && !created.completed,
        "Starting a new run did not record its launch without advancing progress");
    for (std::uint32_t mission=0;mission<campaignMissionCount;++mission) saves.complete(created.id,mission);
    rejects([&] { setup.options(false); });
}
void fixture(Scene& scene,bool upstairs=false) {
    scene.floorplans.reset(); scene.collision.reset(); scene.doors.reset();
    viewer::Model model; model.materials.resize(1);
    interior_fixture::quad(model,{-500,0,-2000},{-500,0,2000},{500,0,2000},{500,0,-2000},"terrain");
    constexpr int houses=50;
    for (int i=0;i<=houses;++i) {
        const auto name=i==houses ? campaignConfig().church : "building_campaign_"+std::to_string(i);
        const auto center=i==houses ? glm::vec3(-275,0,13) : glm::vec3(float(i%10)*20-465,0,float(i/10)*32+980);
        auto house=house_fixture::house(glm::translate(glm::mat4(1),center),upstairs && i==0);
        for (auto& draw:house.draws) if (draw.name.rfind("building_house",0)==0) draw.name.replace(0,14,name);
        house.buildingUses[name]={i==houses?"basilica":"house",{},{}};
        viewer::appendStaticModel(model,std::move(house));
    }
    interior_fixture::bounds(model); scene.model=std::move(model);
    scene.doors=std::make_unique<viewer::DoorLayer>(viewer::prepareDoorPanels(scene.model),scene.physics);
    scene.collision=std::make_unique<viewer::CollisionWorld>(scene.model,std::vector<viewer::TrunkCollider>{},scene.doors.get());
    if (upstairs) {
        scene.collision->enableWindows(scene.model);
        scene.collision->setBoxes(scene.boxes.get());
    }
    scene.collision->setItemBoxes(&scene.groundItems->collisionBodies());
    scene.floorplans=std::make_unique<viewer::FloorplanLayer>(scene.model,*scene.doors,*scene.collision);
    scene.spawnEye={0,1.7f,0};
    scene.collision->setVehicles(scene.vehicles.get());
    auto mesh = test_navmesh::splitQuad({{-500,-2000},{500,-2000},{500,2000},{-500,2000}});
    scene.zombies.enableNavigation(std::make_unique<viewer::ZombieNavigation>(std::move(mesh),scene.zombies.instances.size()));
}
void savedInteriorContents(const Options& options,const std::filesystem::path& directory) {
    CampaignSaves saves(directory);
    const auto run=saves.create("Interior contents");
    saves.complete(run.id,0);
    const std::string name="building_campaign_0";
    std::uint64_t gun=0,looted=0,moved=0;
    std::map<std::uint64_t,glm::vec3> upstairs;
    std::size_t total=0;
    for (int session=0;session<3;++session) {
        Scene scene(options);
        fixture(scene,true);
        World world(scene,{true,"Campaign","",run.id,directory});
        const auto host=world.join("Leader","host","one",true);
        const auto revision=world.missionStatus(host).revision;
        world.missionControl(host,{MissionAction::Ready,revision,true});
        world.missionControl(host,{MissionAction::Start,revision});
        require(world.missionStatus(host).running,"Could not start the interior contents fixture");
        auto& controller=const_cast<ServerPlayer&>(world.players().at(host)).controller;
        auto& floors=*scene.floorplans;
        auto& windows=*scene.collision->windows();
        auto& items=*scene.groundItems;
        auto& boxes=*scene.boxes;
        const auto start=controller.feet();
        auto front=scene.doors->panel(0).center+scene.doors->panel(0).outward*1.6f;
        front.y=.04f;
        const auto& pistol=*scene.initialInventory.definition("pistol");
        if (!session) {
            windows.apply({0,0,3200,127,162,true,166});
            windows.setAngle(2,55);
            controller.teleport(front);
            world.step();
            const auto& plan=floors.resident().at(name);
            const auto center=glm::vec3(-461.f,plan.upperFloors.at(0)+.18f,975.f);
            boxes.add(center,glm::vec3(.2f));
            boxes.add(center+glm::vec3(.5f,0,0),glm::vec3(.22f));
            boxes.retire(1);
            gun=items.add(pistol,0,viewer::WeaponItem{0,6,0},center+glm::vec3(0,0,.4f));
            for (const auto& p:items.poses()) {
                if (!p.entry.item.hasTag("furniture") || p.entry.item.hasTag("wall_mounted") || p.body.center.y>2) continue;
                if (!moved) {
                    moved=p.entry.id;
                    items.collisionBodies().setPose(p.body.index,{150,p.body.halfExtents.y+.05f,0},p.body.rotation);
                } else { looted=p.entry.id; items.erase(looted); break; }
            }
            for (int i=0;i<100;++i) world.step();
            for (const auto& p:items.poses())
                if (p.body.center.y>2.8f && plan.containsInterior(p.body.center)) upstairs[p.entry.id]=p.body.center;
            require(looted && moved && upstairs.count(gun) && upstairs.size()>2,"Fixture needs upstairs contents");
            total=items.count();
            controller.teleport(start); // Save with live contents but a distant return point.
        } else {
            require(!floors.resident().count(name) && items.totalCount()==total && !items.rootBody(gun) &&
                    items.rootBody(moved) && items.rootBody(moved)->pose.center.x>140 &&
                    !boxes.active(0) && boxes.dormantBuilding(0)==name && !boxes.active(1) && boxes.dormantBuilding(1).empty(),
                    "Distant contents must remain records, and moved furniture must stay outdoors");
            require(windows.state(0).broken() && windows.state(2).angle==5500,"Unloaded windows lost their damage or angle");
            if (session==1) {
                const auto added=items.add(pistol,0,viewer::WeaponItem{0,2,0},start+glm::vec3(2,.2f,0));
                require(added>gun,"A new item reused a dormant ground ID");
                ++total;
                for (int i=0;i<100;++i) world.step();
                require(!items.rootBody(gun) && !floors.resident().count(name),"Physics woke the distant building");
            } else {
                controller.teleport(front);
                world.step();
                const auto prop=items.prop(gun);
                const auto* weapon=prop ? items.find(*prop) : nullptr;
                require(floors.resident().count(name) && items.totalCount()==total && !items.rootBody(looted) &&
                        weapon && weapon->weapon && weapon->weapon->loaded==6 && boxes.active(0) &&
                        boxes.pose(0).center.y>3 && !boxes.active(1),"Returning lost, duplicated or refilled interior contents");
                for (const auto& [id,center]:upstairs)
                    require(items.rootBody(id) && glm::distance(items.rootBody(id)->pose.center,center)<.05f,
                            "Upstairs contents fell through their floor after an unloaded save");
                const auto checkOrder=[&] {
                    std::uint64_t previous=0;
                    for (const auto& p:items.poses()) {
                        if (!floors.resident().at(name).containsInterior(p.body.center)) continue;
                        require(p.entry.id>previous,"Interior physics bodies must return in original creation order");
                        previous=p.entry.id;
                    }
                    require(previous==gun,"Creation order must include the last item dropped upstairs");
                };
                checkOrder();
                // Remain in range. Eviction's supported-rest tolerance must
                // not disguise an awake or sliding dining set after a reload.
                for (int i=0;i<150;++i) world.step();
                std::map<std::uint64_t,glm::vec3> chairs;
                for (const auto& p:items.poses()) {
                    if (p.entry.item.prototype()!="furniture_chair") continue;
                    require(!items.prop(p.entry.id)->awake(),"Reloaded chair never went to sleep");
                    chairs.emplace(p.entry.id,p.body.center);
                }
                require(!chairs.empty(),"The furniture fixture must exercise the dining chairs");
                for (int i=0;i<150;++i) world.step();
                for (const auto& [id,center]:chairs)
                    require(!items.prop(id)->awake() && glm::distance(items.rootBody(id)->pose.center,center)<.001f,
                            "A settled chair started sliding after a reload");
                controller.teleport(start);
                for (int i=0;i<300 && floors.resident().count(name);++i) world.step();
                require(!floors.resident().count(name) && !items.rootBody(gun) && !boxes.active(0) &&
                        !prop->valid() && items.rootBody(moved) && items.totalCount()==total,
                        "Live eviction must release settled bodies and preserve the outdoor move");
                controller.teleport(front);
                world.step();
                require(items.count()==total && items.rootBody(gun) && items.rootBody(gun)->pose.center.y>3 &&
                        boxes.active(0) && boxes.pose(0).center.y>3 && !boxes.active(1) && !items.rootBody(looted),
                        "Returning during the same session lost upstairs objects or regenerated looted furniture");
                checkOrder();
                return;
            }
        }
        world.closeSession();
        const auto checkpoint=decodeCheckpoint(saves.read(run.id).checkpoint);
        require(checkpoint.ground.size()==total && checkpoint.boxes.size()==2 && !checkpoint.boxes[0].removed &&
                checkpoint.boxes[0].center.y>3 && checkpoint.boxes[1].removed,"Checkpoint lost boxes or ground records");
        for (const auto& [id,center]:upstairs)
            require(std::count_if(checkpoint.ground.begin(),checkpoint.ground.end(),[&](const auto& item) {
                return item.id==id && item.center==center;
            })==1,"Dormant items must keep their IDs and exact positions across saves");
    }
}
void savedInteriorDoors(const Options& options,const std::filesystem::path& directory) {
    CampaignSaves saves(directory);
    const auto run=saves.create("Interior door damage");
    saves.complete(run.id,0); // The supply mission leaves the fixture houses unpinned.
    std::size_t broken=0,stretched=0;
    for (int session=0;session<3;++session) {
        Scene scene(options);
        fixture(scene);
        World world(scene,{true,"Campaign","",run.id,directory});
        const auto host=world.join("Leader","host","one",true);
        const auto revision=world.missionStatus(host).revision;
        world.missionControl(host,{MissionAction::Ready,revision,true});
        world.missionControl(host,{MissionAction::Start,revision});
        require(world.missionStatus(host).running,"Could not start the door save fixture");
        auto& doors=*scene.doors;
        if (session==1) {
            require(!doors.present(broken) && !doors.present(stretched) && doors.restraint(broken).broken &&
                    doors.restraint(stretched).maxFlexMeters==.035f,
                    "The first reload must restore damage without loading the house");
            world.closeSession();
            continue;
        }

        if (session==0) doors.setAngle(0,.7f);
        require(std::abs(doors.angle(0)-.7f)<.001f,"The active exterior door lost its angle");
        scene.floorplans->update({doors.panel(0).center});
        const auto& panels=scene.floorplans->resident().at("building_campaign_0").doors;
        require(panels.size()>=2,"Expected two interior doors in the fixture house");
        if (session==0) {
            broken=panels[0].id;
            stretched=panels[1].id;
            doors.setAngle(broken,-.6f);
            doors.setRestraint(broken,{.05f,true});
            doors.setAngle(stretched,-.4f);
            doors.setRestraint(stretched,{.035f,false});
            world.closeSession();
        } else {
            require(doors.present(broken) && doors.restraint(broken).broken && doors.angle(broken)==0,
                    "Saving with the house unloaded repaired a broken door or restored its old swing");
            require(doors.present(stretched) && !doors.restraint(stretched).broken &&
                    doors.restraint(stretched).maxFlexMeters==.035f,
                    "Saving with the house unloaded lost permanent door stretch");
        }
    }
}
void savedWeaponCooldowns(const Options& options,const std::filesystem::path& directory) {
    CampaignSaves saves(directory);
    const auto run=saves.create("Weapon cooldowns");
    saves.complete(run.id,0);
    saves.complete(run.id,1);
    auto& clock=viewer::SimulationClock::instance();
    viewer::ItemId smg = 0, spareId = 0, droppedId = 0;
    for (bool reopening:{false,true}) {
        Scene scene(options);
        fixture(scene);
        World world(scene,{true,"Campaign","",run.id,directory});
        const auto id=world.join("Leader","host","one",true);
        const auto revision=world.missionStatus(id).revision;
        world.missionControl(id,{MissionAction::Ready,revision,true});
        world.missionControl(id,{MissionAction::Start,revision});
        require(world.missionStatus(id).running,"Could not start the weapon save fixture");
        auto& player=const_cast<ServerPlayer&>(world.players().at(id));
        auto& weapons=player.weapons;
        if (!reopening) {
            for (const auto& pose:scene.groundItems->poses()) {
                const auto& item=pose.entry.item;
                if (item.prototype()=="submachine_gun") smg=item.id();
                else if (item.prototype()!="smg_rounds") continue;
                const auto place=viewer::pickupPlacement(player.inventory,item,pose.entry.quantity);
                require(place && scene.groundItems->take(pose.entry.id,player.inventory,weapons,*place,pose.body.center),
                        "Could not pick up the Basilica SMG and ammunition");
            }
            clock.advance(1810);
            require(smg && weapons.equip(1,smg),"Missing SMG before saving");
            weapons.trigger(true);
            require(weapons.fire(clock.seconds()) && player.weaponReload.begin(weapons,player.inventory,clock.seconds()),
                    "Could not fire and start reloading the SMG");
            clock.advance(50);
            require(player.weaponReload.update(weapons,player.inventory,clock.seconds())==1,
                    "Could not refill the SMG before saving");
            const auto spare=scene.groundItems->instances().create(*player.inventory.find(smg));
            spareId=spare.id();
            const auto place=viewer::pickupPlacement(player.inventory,spare,0);
            require(place && player.inventory.insert(spare,0,*place) &&
                    weapons.storeWeapon(spare,{1,7,clock.seconds()+.05}),"Could not stow a cooling spare");
            const auto dropped=scene.groundItems->instances().create(*scene.initialInventory.definition("pistol"));
            droppedId=dropped.id();
            scene.groundItems->place(dropped,0,
                viewer::WeaponItem{0,6,clock.seconds()+.25},player.controller.feet()+glm::vec3(0,.3f,1));
            world.closeSession();

            // Seed a rollback point with the stale deadline written by the original host.
            const auto held=saves.read(run.id);
            auto baseline=decodeCheckpoint(held.checkpoint);
            baseline.positions.clear();
            baseline.deployedCount=baseline.issued=0;
            for (auto& item:baseline.operators.at("host:one").inventory.items) if (item.id==smg) {
                require(item.weapon && item.weapon->readyAt==0,"The save kept an expired firing deadline");
                item.weapon->readyAt=1810.08;
            }
            saves.checkpoint(held,held.checkpoint,encodeCheckpoint(baseline),false);
            continue;
        }
        require(clock.seconds()==0 && weapons.equip(1,smg) && weapons.equipped().loaded==30,
                "The reopened campaign lost the loaded SMG");
        weapons.trigger(true);
        require(weapons.fire(clock.seconds()) && weapons.equipped().loaded==29,
                "A cooled SMG could not fire immediately after restarting the campaign");
        require(weapons.equip(1,spareId) && weapons.equipped().loaded==7,"The spare SMG lost its magazine");
        weapons.trigger(true);
        clock.advance(.04);
        require(!weapons.fire(clock.seconds()),"Restarting let a cooling spare fire early");
        clock.advance(.02);
        require(weapons.fire(clock.seconds()),"The spare SMG stayed locked after its cooldown");
        const auto drops=scene.groundItems->poses();
        require(std::any_of(drops.begin(),drops.end(),[&](const auto& pose) {
            const auto& entry=pose.entry;
            return entry.item.id()==droppedId && entry.weapon && entry.weapon->loaded==6 && entry.weapon->readyAt==.25;
        }),"The dropped pistol lost its remaining cooldown");
        world.missionControl(id,{MissionAction::Retreat,world.missionStatus(id).revision});
        clock.advance(60);
        world.missionControl(id,{MissionAction::Reset,world.missionStatus(id).revision});
        require(!world.missionStatus(id).onHold && weapons.equip(1,smg) && weapons.equipped().loaded==30,
                "Reset did not restore the original magazine");
        weapons.trigger(true);
        require(weapons.fire(clock.seconds()),"A stale firing deadline blocked a saved SMG after reset");
        require(std::abs(weapons.carriedWeapon(spareId).value().readyAt-clock.seconds()-.05)<1e-9,
                "Reset did not restore the spare's cooldown on the current clock");
    }
}
void campaignCalendar(const Options& options,const std::filesystem::path& directory) {
    CampaignCheckpoint invalid;
    invalid.elapsedTicks=UINT64_MAX;
    rejects([&] { encodeCheckpoint(invalid); });
    Snapshot malformed;
    malformed.campaignTick=UINT64_MAX;
    rejects([&] { encode(malformed); });

    CampaignSaves saves(directory);
    const auto run=saves.create("Campaign calendar");
    for (int session=0;session<3;++session) {
        Scene scene(options);
        fixture(scene);
        if (session==0) {
            // Start the mission during the opening storm, with a nonzero rollback point.
            CampaignCheckpoint previous;
            previous.fingerprint=scene.fingerprint;
            previous.elapsedTicks=100*60;
            saves.checkpoint(run,encodeCheckpoint(previous),{},false);
        }
        World world(scene,{true,"Campaign","",run.id,directory});
        const auto id=world.join("Leader","host","one",true);
        const auto control=[&](MissionAction action) {
            world.missionControl(id,{action,world.missionStatus(id).revision,true});
        };
        const auto start=[&] {
            control(MissionAction::Ready);
            control(MissionAction::Start);
            require(world.missionStatus(id).running,"Could not start calendar fixture");
        };
        if (session==0) {
            while (world.tick()<100*60) world.step();
            start();
            require(world.snapshot(id).worldTick()==100*60,"Briefing advanced the field clock");
            const auto waiting=world.join("Still in briefing");
            world.step();
            require(world.snapshot(waiting).worldTick()==100*60+1,"One player in briefing paused a deployed teammate");
            world.leave(waiting);
            control(MissionAction::Retreat);
            while (world.tick()<1860*60) world.step();
            start();
            require(world.snapshot(id).worldTick()==100*60+1,"Retry or hold changed the campaign clock");
            world.closeSession();
            // Seed the last tick before 31 minutes without running 111,599 physics steps.
            const auto saved=saves.read(run.id);
            auto field=decodeCheckpoint(saved.checkpoint);
            field.elapsedTicks=1860*60-1;
            saves.checkpoint(saved,encodeCheckpoint(field),saved.baseline,false);
            continue;
        }
        if (session==1) {
            start();
            world.step();
            control(MissionAction::SaveAndExit);
            const auto saved=saves.read(run.id);
            require(world.savedAndExiting() && decodeCheckpoint(saved.checkpoint).elapsedTicks==1860*60 &&
                    decodeCheckpoint(saved.baseline).elapsedTicks==100*60,"Save lost elapsed time or the first deployment");
            continue;
        }

        start();
        Snapshots playback;
        const auto receive=[&] {
            const auto packet=encode(world.snapshot(id));
            require(playback.push(std::get<Snapshot>(decode(packet.data(),packet.size())),double(world.tick())/60),
                    "Calendar snapshot rejected");
        };
        receive();
        const auto now=viewer::gameCalendarTime(scene.dayNight,playback.worldSeconds());
        require(playback.animationSeconds()==0 && playback.worldSeconds()==1860 && now.day==3 && now.clock=="01:12" &&
                scene.dayNight.moonPhaseAt(playback.worldSeconds())==1 &&
                viewer::sleepGuardSightRange(scene.dayNight.hourAt(playback.worldSeconds()))==50,
                "Reopening changed the date, moon or night watch range");

        // Sleep on the fixture's open ground, out of earshot of settling furniture.
        const_cast<ServerPlayer&>(world.players().at(id)).controller.teleport({0,.04f,0});
        for (std::size_t z=0;z<scene.zombies.instances.size();++z) scene.zombies.setInteriorSleeping(z,true);
        Command sleep;
        sleep.sequence=1;
        sleep.sleepAction=viewer::SleepAction{viewer::SleepActionKind::Suggest,playback.latest().sleepPlan.revision,30};
        Commands commands{{sleep}};
        commands.missionAttempt=playback.latest().missionAttempt;
        world.submit(id,commands);
        for (int i=0;i<30;++i) world.step();
        receive();
        require(world.simulationRate()==30 && playback.latest().sleepPlan.sleeping,"Campaign sleep was interrupted");
        require(playback.latest().sleepPlan.endsAt>25 && playback.latest().sleepPlan.endsAt<26,
                "The sleep deadline used the saved calendar instead of the session clock");
        require(playback.animationSeconds()==.5 && playback.worldSeconds()==1860.5,
                "Campaign sleep counted acceleration twice");
        control(MissionAction::Retreat);
        while (world.tick()<125*60) world.step();
        const auto late=world.join("Late arrival");
        require(world.snapshot(late).worldTick()==1860*60+30,"Late arrival lost the paused calendar");
        world.leave(late);
        control(MissionAction::Reset);
        require(decodeCheckpoint(saves.read(run.id).checkpoint).elapsedTicks==100*60,
                "Reset did not persist the original deployment time");
        start();
        receive();
        require(playback.animationSeconds()==125 && playback.worldSeconds()==100 &&
                viewer::WeatherOptions{}.at(playback.worldSeconds()).rain>.9f,
                "Reset did not restore the original storm independently of the session clock");
    }
}
void boardBasilicaTruck(Scene& scene,World& world,std::uint32_t id,std::size_t seat);

void traceEncounter(const std::filesystem::path& map, const std::filesystem::path& directory) {
    Options options;
    options.map = map;
    options.campaignMode = true;
    options.zombieAssets = TEST_ZOMBIE_MODEL;
    options.trees = options.forests = options.birds = false;
    options.dogCount = 0;
    options.zombieCount = campaignConfig().slots;
    Scene scene(options);
    fixture(scene);
    scene.collision->installTrunks({{{0,0,40}, .65f, 4.f}, {{8.7f,0,40}, .6f, 1.55f}, {{-5,0,15}, .8f, 4.f}});
    const auto run = CampaignSaves(directory).create("Private campaign name");
    World world(scene, {true,"Campaign","",run.id,directory});
    const auto host = world.join("Private operator name","host","one",true);
    const auto revision = world.missionStatus(host).revision;
    world.missionControl(host,{MissionAction::Ready,revision,true});
    world.missionControl(host,{MissionAction::Start,revision});
    require(world.missionStatus(host).running,"Could not start the trace encounter");
    auto& zombies = scene.zombies;
    zombies.setScenarioRoutes(std::vector<std::optional<glm::vec3>>(zombies.instances.size()));
    for (std::size_t i=0; i<zombies.instances.size(); ++i) zombies.setInteriorSleeping(i,true);
    zombies.respawnZombie(0,glm::mat4(1));
    zombies.respawnZombie(1,glm::translate(glm::mat4(1),glm::vec3(3,0,90)));
    auto& player = const_cast<ServerPlayer&>(world.players().at(host));
    const auto place = [&](glm::vec3 feet) {
        player.controller.teleport(feet);
        player.camera.setPosition(player.controller.eyePosition());
        player.replicationView = ReplicationView{player.camera.position(),90,0};
    };
    place({4,0,80});
    world.step();
    require(zombies.behaviors.find(0)->state == viewer::ZombieState::idle, "Distant player must remain unnoticed");
    place({0,0,10});
    while (world.tick()<7) world.step();
    require(zombies.behaviors.find(0)->state == viewer::ZombieState::chasing, "Expected immediate close chase");
    place({0,1,80}); // A real landing for the nearby listener behind the player.
    while (world.tick()<65) world.step();
    const auto& b = *zombies.behaviors.find(0);
    require(b.sight == viewer::ZombieSight::none && b.target.z == 10 && b.state == viewer::ZombieState::chasing,
            "Trunk must block sight without refreshing the target");
    place({-5,0,80});
    while (world.tick()<125) world.step();
    require(b.sight == viewer::ZombieSight::full && b.target.x == -5, "Reacquisition must refresh memory");
    place({20,0,80});
    while (world.tick()<185) world.step();
    require(b.awareness.previous == viewer::ZombieSight::partial && b.sight == viewer::ZombieSight::none &&
            b.target.x == -5 && b.state == viewer::ZombieState::chasing,
            "A distant head above low cover must not refresh pursuit");
    place({20,0,180});
    world.step();
    require(b.perceptionSuspended && b.target.z == 80, "Suspension must keep the last sighting");
    place({-9,0,20});
    world.step();
    require(!b.perceptionSuspended && b.awareness.previous == viewer::ZombieSight::none && b.target.x == -5,
            "Nearby cover must hide the whole rig on reentry");

    // Board as in the supply run and look through the windshield at the seated rig.
    zombies.setInteriorSleeping(0,true);
    zombies.setInteriorSleeping(1,true);
    auto& cars=*scene.vehicles;
    std::size_t truck=0;
    while (truck<cars.typeCount() && cars.typeConfig(truck).id!="japanese_kei_truck_1990s") ++truck;
    require(truck<cars.typeCount() && !cars.count(),"Expected the campaign truck type and no parked vehicles");
    cars.add({30,viewer::vehiclePivotHeight,0},0,truck);
    boardBasilicaTruck(scene,world,host,0);
    cars.movePanel(0,viewer::VehiclePart::FrontLeft,0);
    zombies.respawnZombie(2,glm::translate(glm::mat4(1),glm::vec3(30,0,-8)));
    world.step();
    const auto* observer=zombies.behaviors.find(2);
    require(observer && observer->sight==viewer::ZombieSight::partial &&
            observer->state==viewer::ZombieState::investigating,
            "The cab should hide part of the driver and prevent immediate full recognition");
}

void furnishedStarts(const Options& options,const std::filesystem::path& directory,bool actualMap) {
    // The run ID seeds house selection. These layouts put a sink over the
    // leader in the fixture and a sofa under a late arrival on the real map.
    const std::string run=actualMap ? "1798568441096934350-3516041327" : "1798568441097502538-1863539248";
    std::filesystem::create_directories(directory);
    std::ofstream(directory/(run+".run"),std::ios::binary) << runHeader(run,"Furnished starts").dump() << '\n';
    Scene scene(options);
    if (!actualMap) fixture(scene);
    World world(scene,{true,"Campaign","",run,directory});
    const auto host=world.join("Leader","host","one",true);
    const auto revision=world.missionStatus(host).revision;
    world.missionControl(host,{MissionAction::Ready,revision,true});
    world.missionControl(host,{MissionAction::Start,revision});
    require(world.missionStatus(host).running,"Could not start the furnishing regression");
    for (std::size_t i=1;i<maxPlayers;++i) {
        const auto id=world.join("Guest "+std::to_string(i));
        world.missionControl(id,{MissionAction::Ready,world.missionStatus(id).revision,true});
        require(world.players().at(id).deployed,"Could not deploy a late arrival");
    }
    for (std::size_t i=0;i<scene.zombies.instances.size();++i) scene.zombies.setInteriorSleeping(i,true);
    std::map<std::uint32_t,glm::vec3> starts;
    for (const auto& [id,p]:world.players()) starts.emplace(id,p.controller.feet());
    constexpr std::array colors{"spray_white","spray_beige","spray_red"};
    const auto gear=4*maxPlayers+colors.size();
    require(scene.groundItems->count()==gear,"Missing axes, spray cans or neighboring firearms");
    for (int tick=0;tick<12;++tick) world.step();
    require(scene.groundItems->count()>gear,"Starting houses were never furnished");
    std::set<viewer::ItemId> issued;
    std::set<std::string> pistols,shotguns;
    const auto reserved=world.missionStatus(host).buildings;
    require(reserved.size()==3*maxPlayers,"Expected a start and two distinct gun houses per slot");
    for (const auto& pose:scene.groundItems->poses()) {
        const auto& item=pose.entry.item;
        if (item.prototype()!="pistol" && item.prototype()!="shotgun") continue;
        const auto house=scene.floorplans->footprints().find(pose.body.center);
        const auto* graph=house ? scene.floorplans->navigationGraph(*house) : nullptr;
        require(graph && graph->roomAt(pose.body.center) && issued.insert(item.id()).second &&
            std::find(reserved.begin(),reserved.begin()+maxPlayers,*house)==reserved.begin()+maxPlayers,
            "A firearm landed outside a reachable neighbor or in a starting house");
        const bool shotgun=item.prototype()=="shotgun";
        require(pose.entry.weapon && pose.entry.weapon->slot==(shotgun?2u:0u) &&
            pose.entry.weapon->loaded==(shotgun?6:12) && (shotgun ? shotguns : pistols).insert(*house).second,
            "Neighboring gun missing its magazine or sharing a house with a duplicate");
    }
    require(pistols.size()==2*maxPlayers && shotguns.size()==maxPlayers &&
        std::includes(pistols.begin(),pistols.end(),shotguns.begin(),shotguns.end()),
        "Each deployment must stock two more houses, one with an extra shotgun");
    for (const auto& [id,p]:world.players()) {
        const auto feet=p.controller.feet();
        require(p.controller.grounded() && glm::distance(feet,starts.at(id))<.06f,
            "Furnishing displaced a campaign player from the starting floor");
        const auto* knife=p.weapons.craftedItem();
        require(p.weapons.slot()==viewer::craftedSlot && viewer::isKnife(knife) && p.inventory.items().size()==1 &&
                p.inventory.owns(knife->id()) && p.inventory.hotbar()[1]==knife->id() && issued.insert(knife->id()).second,
                "Each operator needs a distinct equipped knife on shortcut 1");
        const auto slot=id-host;
        const auto* graph=scene.floorplans->navigationGraph(world.missionStatus(id).buildings.at(slot));
        const auto nearby=scene.groundItems->nearby(feet);
        auto inventory=p.inventory;
        auto weapons=p.weapons;
        bool axe=false,paint=false;
        for (const auto& entry:nearby) {
            const auto& item=entry.item;
            if (item.hasTag("furniture")) continue;
            const auto center=scene.groundItems->rootBody(entry.id)->pose.center;
            require(graph && graph->roomAt(center)==graph->roomAt(feet) && issued.insert(item.id()).second,
                    "House gear was outside the safe room or reused an ID");
            const auto aim=p.camera.aimed(center-p.camera.position());
            require(scene.groundItems->equip(weapons,inventory,aim,*scene.collision,{}) &&
                    weapons.equipped().itemId==item.id() && inventory.owns(knife->id()),
                    "Cannot equip house gear from the starting position or lost the knife");
            if (item.prototype()=="reference_axe") {
                require(!axe && weapons.slot()==viewer::craftedSlot && item.crafted(),"Expected one ready-to-use axe");
                axe=true;
            } else {
                require(!paint && slot<colors.size() && item.prototype()==colors[slot] &&
                        item.liquidFillLitres()==viewer::sprayCapacityLitres && viewer::spraySlot(weapons.slot()),
                        "Unexpected spray can, wrong colour or missing paint");
                paint=true;
            }
        }
        require(axe && paint==(slot<colors.size()),"Furnishing made starting gear unreachable");
        viewer::WeaponSwitch draw;
        require(draw.begin(weapons,inventory,viewer::craftedSlot,0,knife->id()) && draw.update(weapons,inventory,30) &&
                weapons.equipped().itemId==knife->id(),"Cannot switch back to the starting knife");
    }
    const auto saved=CampaignSaves(directory).read(run);
    require(saved.lastItemId==issued.size(),"Every starting item must advance the saved run counter once");
    for (const auto& pose : scene.groundItems->poses()) if (pose.entry.item.hasTag("furniture"))
        require(issued.insert(pose.entry.item.id()).second,"New furniture reused a campaign item ID");
    const auto furnishedSerial=scene.groundItems->instances().lastSerial();
    require(furnishedSerial==issued.size(),"Kits and furniture must use the same sequence");

    // All eight starts have saved return points. The departing guest must
    // not lock the last clear house or leave their replacement without a knife.
    const auto ground=scene.groundItems->count();
    const auto last=world.players().rbegin()->first;
    world.leave(last);
    const auto replacement=world.join("Replacement","visitor","new");
    world.missionControl(replacement,{MissionAction::Ready,world.missionStatus(replacement).revision,true});
    const auto& newcomer=world.players().at(replacement);
    const auto* knife=newcomer.weapons.craftedItem();
    require(newcomer.deployed && glm::distance(newcomer.controller.feet(),starts.at(last))<.06f &&
            viewer::isKnife(knife) && !issued.count(knife->id()) && newcomer.inventory.hotbar()[1]==knife->id() &&
            scene.groundItems->count()==ground && CampaignSaves(directory).read(run).lastItemId==furnishedSerial+1,
            "Reusing the last free house must issue just one new personal knife");

    // Both houses are now used and empty, but only the host plans to return
    // inside one. The other player left after walking to extraction.
    const auto walker=host+1;
    const_cast<ServerPlayer&>(world.players().at(walker)).controller.teleport(world.missionStatus(host).extraction);
    world.leave(walker);
    world.missionControl(host,{MissionAction::Retreat,world.missionStatus(host).revision});
    const auto late=world.join("Late arrival","visitor","other");
    world.missionControl(late,{MissionAction::Ready,world.missionStatus(late).revision,true});
    world.missionControl(host,{MissionAction::Ready,world.missionStatus(host).revision,true});
    require(world.players().at(late).deployed && world.players().at(host).deployed &&
            glm::distance(world.players().at(late).controller.feet(),starts.at(walker))<.06f &&
            glm::distance(world.players().at(host).controller.feet(),starts.at(host))<.06f &&
            scene.groundItems->count()==ground && CampaignSaves(directory).read(run).lastItemId==furnishedSerial+2,
            "A reusable house was available away from the host's return point");
}
void roundtrip(const Message& message) {
    const auto bytes=encode(message); require(encode(decode(bytes.data(),bytes.size()))==bytes,"Mission wire roundtrip changed");
}
const PlayerState& survivorIn(const Snapshot& snapshot, std::uint32_t id) {
    for (const auto& player : snapshot.players) if (player.id == id) return player;
    throw std::runtime_error("Missing campaign survivor");
}
void checkLootedSnapshot(Snapshot source, std::uint32_t id) {
    const auto bytes=encode(source);
    auto received=std::get<Snapshot>(decode(bytes.data(),bytes.size()));
    const auto& inventory=survivorIn(received,id).inventoryState;
    require(inventory && inventory->items.size()==7,"Missing carried knife or individually collected firearms");
    // Stepping through pickups animates the hands. The wire decomposes body
    // matrices into sizes and quaternions, so compare those before re-encoding.
    for (auto& player:received.players) if (player.melee.enabled) {
        const auto& parts=survivorIn(source,player.id).melee.parts;
        for (std::size_t i=0;i<parts.size();++i)
            for (int col=0;col<4;++col)
                require(glm::distance(parts[i][col],player.melee.parts[i][col])<1e-5f,"Body pose changed in transit");
        player.melee.parts=parts;
    }
    require(encode(received)==bytes,"Looted campaign snapshot changed in transit");
}
PlayerState observed(World& world, std::uint32_t id) {
    const auto bytes = encode(world.snapshot(id));
    const auto snapshot = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
    return survivorIn(snapshot,id);
}
void resumedStarts(const Options& options,const std::filesystem::path& directory) {
    CampaignSaves saves(directory);
    const auto run=saves.create("Return positions");
    glm::vec3 original;
    viewer::ItemId knife = 0;
    for (bool reopening:{false,true}) {
        Scene scene(options);
        fixture(scene);
        World world(scene,{true,"Campaign","",run.id,directory});
        // On resume the newcomer connects before either returning operator.
        const auto first=world.join(reopening?"Newcomer":"Leader",reopening?"third":"host","one",true);
        const auto guest=world.join("Guest","guest","two");
        const auto leader=reopening ? world.join("Leader","host","one") : first;
        const auto control=[&](std::uint32_t id,MissionAction action) {
            world.missionControl(id,{action,world.missionStatus(id).revision,true});
        };
        for (const auto& [id,p]:world.players()) control(id,MissionAction::Ready);
        control(first,MissionAction::Start);
        require(world.missionStatus(first).running,"Could not start return position fixture");
        const auto& players=world.players();
        if (!reopening) {
            original=players.at(leader).controller.feet();
            knife=players.at(leader).inventory.hotbar()[1].item;
            world.closeSession();
            continue;
        }
        require(glm::distance(players.at(leader).controller.feet(),original)<.01f &&
                players.at(leader).inventory.owns(knife) &&
                scene.floorplans->footprints().find(players.at(first).controller.feet())!=
                    scene.floorplans->footprints().find(original),
                "A new arrival displaced a saved operator when the join order changed");

        // Another survivor walks into a withdrawn teammate's spot. Even the
        // first half-metre ring is too close for two standing players.
        const glm::vec3 spot(0,.04f,0);
        const_cast<ServerPlayer&>(players.at(leader)).controller.teleport(spot);
        control(leader,MissionAction::Retreat);
        const_cast<ServerPlayer&>(players.at(guest)).controller.teleport(spot);
        const auto serial=saves.read(run.id).lastItemId;
        control(leader,MissionAction::Ready);
        const auto& back=players.at(leader);
        const auto& other=players.at(guest).controller;
        const auto feet=back.controller.feet();
        const auto distance=glm::length(glm::vec2(feet.x-spot.x,feet.z-spot.z));
        require(back.deployed && other.feet()==spot && distance>=back.controller.bodyRadius()+other.bodyRadius() &&
                distance<=4.01f && std::abs(feet.y-spot.y)<.1f && saves.read(run.id).lastItemId==serial,
                "An occupied return point must recover nearby without moving the occupant or issuing gear");

        // Empty hands are not proof that the operator never received a knife.
        auto& newcomer=const_cast<ServerPlayer&>(players.at(first));
        newcomer.controller.teleport({10,.04f,0});
        const auto dropped=newcomer.inventory.hotbar()[1].item;
        Command discard;
        discard.sequence=newcomer.resolved+1;
        discard.preserveEquippedSlot=true;
        discard.inventoryActions={{viewer::InventoryDragActionKind::DiscardEquipped,0,""}};
        world.submit(first,Commands{{discard},0,{},world.snapshot(first).missionAttempt});
        for (int tick=0;tick<6 && newcomer.resolved<discard.sequence;++tick) world.step();
        require(newcomer.resolved==discard.sequence && !newcomer.inventory.owns(dropped),
                "Could not discard the newcomer's starting knife");
        control(first,MissionAction::Retreat);
        control(first,MissionAction::Ready);
        const auto ground=scene.groundItems->poses();
        require(newcomer.deployed && newcomer.inventory.items().empty() && saves.read(run.id).lastItemId==serial &&
                std::count_if(ground.begin(),ground.end(),[&](const auto& p){return p.entry.item.id()==dropped;})==1,
                "Rejoining replaced or removed a discarded knife");
    }
}
void unarmedCombat(World& world, std::uint32_t id, ServerPlayer& player) {
    auto sequence = player.resolved;
    const auto send = [&](std::size_t slot, bool left = false) {
        Command command;
        command.sequence = ++sequence;
        command.slot = static_cast<std::uint8_t>(slot);
        command.preserveEquippedSlot = slot == player.weapons.slot();
        command.left = left;
        world.submit(id, Commands{{command},0,{},world.snapshot(id).missionAttempt});
        world.step();
    };
    for (int i = 0; i < 12; ++i) world.step();
    require(player.controller.grounded() && player.started, "Campaign player never settled on the ground");
    // At some house spawns a punch hits a wall and starts returning on its
    // first tick. Use the clear road for the in-flight animation assertions.
    player.controller.teleport(world.missionStatus(id).extraction);
    for (int i = 0; i < 12; ++i) world.step();
    require(player.controller.grounded() && world.missionStatus(id).running, "Unarmed test needs clear footing");
    // Stow the starting knife before exercising zero-delay skill switches.
    send(viewer::punchSlot);
    for (int i=0;i<180 && player.weaponSwitch.pending();++i) world.step();
    require(player.weapons.slot()==viewer::punchSlot,"Could not stow the starting knife");
    auto shots = player.shots;
    const auto strike = [&](std::size_t slot) {
        send(slot);
        const auto selected = observed(world, id);
        if (selected.resolved != sequence || selected.slot != slot || selected.weaponSwitchRemaining)
            throw std::runtime_error("Unarmed switch requested slot " + std::to_string(slot) + " at " +
                std::to_string(sequence) + ", received " + std::to_string(selected.slot) + " at " +
                std::to_string(selected.resolved) + " remaining " + std::to_string(selected.weaponSwitchRemaining));
        const auto strain = player.controller.exertion().strain;
        const bool tired = player.controller.exertion().stamina < .02f;
        send(slot, true);
        const auto attack = observed(world, id);
        require(attack.shots == ++shots && (slot == viewer::kickSlot ? attack.kick.active() :
                    attack.melee.enabled && attack.punchSequence == sequence && attack.melee.striking),
                "Repeated skill switches must still launch and replicate each attack");
        require(!tired || attack.movement.exertion.strain > strain,"Exhausted campaign attack lost its strain cost");
        for (int i = 0; i < 35; ++i) send(slot);
    };
    strike(viewer::kickSlot);
    strike(viewer::punchSlot);
    player.controller.spendCombatStamina(player.controller.exertion().stamina);
    strike(viewer::kickSlot);
    strike(viewer::punchSlot);
}
const viewer::GroundItemPose& supplyCrate(const std::vector<viewer::GroundItemPose>& poses,glm::vec3 supply) {
    const auto crate=std::find_if(poses.begin(),poses.end(),[&](const auto& box) {
        return box.entry.item.hasTag("crate") && glm::distance(supply,box.body.center)<1.f;
    });
    require(crate!=poses.end(),"A loose supply was outside its crate");
    return *crate;
}
glm::vec3 besideCrate(const Scene& scene,glm::vec3 center) {
    // The loose lid can overhang the truck side. Keep the same reach and
    // capsule clearance when stepping to either side of it.
    for (float degrees:{0.f,45.f,-45.f}) {
        const auto angle=glm::radians(degrees);
        auto position=center+1.15f*glm::vec3(std::sin(angle),0,std::cos(angle));
        const auto floor=scene.collision->groundAt(position.x,position.z,center.y-2,center.y+1,true);
        if (!floor) continue;
        position.y=floor->height+.04f;
        if (scene.collision->contacts(position,.32f,1.8f).empty()) return position;
    }
    throw std::runtime_error("Supply crate approach is blocked");
}

using SupplyCopies=std::map<std::string,std::vector<viewer::ItemId>>;
SupplyCopies collectAndUseSupplies(World& world, std::uint32_t id, ServerPlayer& player, const Scene& scene,
                                    bool firearmsOnly=false) {
    using Kind = viewer::InventoryDragActionKind;
    auto inventory = player.inventory;
    auto weapons = player.weapons;
    const auto starter=inventory.hotbar()[1].item;
    require(inventory.items().size()==1 && viewer::isKnife(inventory.find(starter)),
            "The escape knife did not carry over to the supply run");
    SupplyCopies copies;
    auto sequence = player.resolved;
    const auto send = [&](Command command) {
        command.sequence = ++sequence;
        const auto bytes = encode(Commands{{command},0,{},world.snapshot(id).missionAttempt});
        const auto packet = std::get<Commands>(decode(bytes.data(), bytes.size()));
        world.submit(id, packet);
        world.submit(id, packet); // Retransmission must not repeat a draw or an attack.
        world.step();
        const auto state = observed(world, id);
        require(state.resolved == sequence && state.inventoryState &&
                applyInventory(inventory, scene.initialInventory, *state.inventoryState),
                "Could not restore a campaign inventory snapshot");
        applyCarriedWeapons(weapons, inventory, state);
        return state;
    };
    for (int i = 0; i < 60; ++i) world.step(); // Let the supplies and lids fall.
    const auto cache=world.missionStatus(id);
    auto expectedHotbar = inventory.hotbar();
    constexpr std::array freeKeys{2, 3, 4, 5, 6, 8, 9}; // Punch, knife and Kick stay assigned.
    std::size_t nextKey = 0;
    const auto poses=scene.groundItems->poses();
    for (const auto& pose : poses) {
        if (glm::distance(pose.body.center,cache.target)>16 || pose.entry.item.hasTag("furniture")) continue;
        const auto& crate=supplyCrate(poses,pose.body.center);
        if (firearmsOnly && crate.entry.item.prototype()!="supply_firearms_crate") continue;
        player.controller.teleport(besideCrate(scene,crate.body.center));
        const auto& entry = pose.entry;
        const auto placement = [&]() -> viewer::InventoryDragAction {
            auto candidate = inventory;
            for (const auto& [reference, container] : inventory.layout())
                for (int y = 0; y < container.grid.height; ++y)
                    for (int x = 0; x < container.grid.width; ++x)
                        if (candidate.insert(entry.item, entry.quantity, {reference, x, y, 0}))
                            return {Kind::TakeGround, 0, reference, x, y, 0, entry.id};
            throw std::runtime_error("No space for " + std::to_string(entry.item.id()));
        };
        Command pickup;
        pickup.slot = viewer::punchSlot;
        pickup.preserveEquippedSlot = true;
        pickup.inventoryActions.push_back(placement());
        send(pickup);
        if (!inventory.owns(entry.item.id()) || scene.groundItems->prop(entry.id))
            throw std::runtime_error("Could not collect " + std::to_string(entry.item.id()));
        const auto& type = entry.item.prototype();
        copies[type].push_back(entry.item.id());
        const bool weapon = type == "pistol" || type == "submachine_gun" || type == "hunting_knife" ||
            (type == "he_grenade" && copies[type].size() == 1);
        if (weapon && nextKey < freeKeys.size()) expectedHotbar[freeKeys[nextKey++]] = entry.item.id();
        require(inventory.hotbar() == expectedHotbar && player.inventory.hotbar() == expectedHotbar,
                "The server and snapshot must bind weapons in pickup order until the hotbar fills");
    }
    if (firearmsOnly) return copies;
    const auto& pistols=copies.at("pistol");
    const auto& smgs=copies.at("submachine_gun");
    const auto& knives=copies.at("hunting_knife");
    require(pistols.size()==4 && smgs.size()==2 && knives.size()==2,"Missing supply weapons");
    Command shortcuts;
    shortcuts.slot = viewer::punchSlot;
    shortcuts.preserveEquippedSlot = true;
    int number = 1;
    for (const auto& item : {pistols[0],smgs[0],knives[0],pistols[1],smgs[1],knives[1]})
        shortcuts.inventoryActions.push_back({Kind::AssignShortcut, item, "", number++});
    // Keep the remaining pistols unbound for the rejected draw below.
    for (int key : {8, 9}) shortcuts.inventoryActions.push_back({Kind::AssignShortcut, 0, "", key});
    const auto initial = send(shortcuts);
    require(initial.slot == viewer::punchSlot && inventory.items().size() == 21 && inventory.owns(starter) &&
            inventory.findByType("weapon").size() == 12 && inventory.findByTag("crafted").size() == 3 &&
            inventory.ammoCount("pistol_rounds") == 120 && inventory.ammoCount("smg_rounds") == 240 &&
            copies.at("he_grenade").size() == 6 && weapons.state(4).loaded == 1 && weapons.state(4).reserve == 5,
            "One survivor must retain the entire supply cache without auto-equipping a gun");

    auto invalid = initial.inventoryState.value();
    invalid.hotbar[1] = {};
    for (auto& entry : invalid.items) if (entry.id == pistols[1]) {
        entry.weapon.value().loaded = 13;
        require(!applyInventory(inventory, scene.initialInventory, invalid) && inventory.hotbar()[1] == pistols[0],
                "An overfilled stowed magazine partially replaced the current inventory");
        entry.weapon = viewer::WeaponItem{1, 3, 0};
        require(!applyInventory(inventory, scene.initialInventory, invalid) && inventory.hotbar()[1] == pistols[0],
                "A pistol accepted a magazine from a different weapon type");
    }
    for (const auto& invalidItem : {pistols[2],smgs[0],viewer::ItemId(99999)}) {
        Command request;
        request.slot = 0;
        request.switchItem = invalidItem;
        const auto rejected = send(request);
        require(rejected.slot == viewer::punchSlot && rejected.weaponSwitchRemaining == 0,
                "An unbound or mismatched shortcut started a draw");
    }
    const auto select = [&](int key, std::size_t expected) {
        const auto actions = viewer::actionShortcuts(inventory);
        viewer::ActionSelection selection;
        selection.highlight(key);
        const auto target = selection.confirm(actions, weapons.slot(), weapons.equipped().itemId);
        require(target == expected, "Assigned item did not resolve to the requested combat action");
        Command draw;
        draw.slot = static_cast<std::uint8_t>(*target);
        draw.switchItem = actions[key].item;
        const auto previous = weapons.equipped().itemId;
        const auto pending = send(draw);
        if (pending.weaponSwitchRemaining <= 0 || pending.equippedItem != previous)
            throw std::runtime_error("Draw of " + std::to_string(draw.switchItem) + " from " + std::to_string(previous) +
                " reported " + std::to_string(pending.equippedItem) + " with " + std::to_string(pending.weaponSwitchRemaining) + " s left");
        viewer::SimulationClock::instance().advance(pending.weaponSwitchRemaining);
        Command follow;
        follow.preserveEquippedSlot = true;
        follow.slot = pending.slot; // Simulate a movement command sent before the acknowledgement.
        const auto equipped = send(follow);
        require(equipped.slot == expected && equipped.equippedItem == draw.switchItem &&
                weapons.equipped().itemId == draw.switchItem && !equipped.weaponSwitchRemaining,
                "Draw did not equip the exact shortcut instance on the client and server");
    };
    const auto attack = [&](int rounds) {
        Command command;
        command.slot = static_cast<std::uint8_t>(weapons.slot());
        command.preserveEquippedSlot = true;
        command.left = true;
        if (rounds) command.firearmShot = FirearmShot{command.slot, {}};
        else command.drag = {45, 0};
        const auto before = player.shots;
        const auto state = send(command);
        require(state.shots == before + 1 && (rounds ? state.loaded == std::uint32_t(rounds - 1) :
                state.sword.elapsed >= 0 && state.equippedCrafted() && state.equippedCrafted()->id == state.equippedItem),
                "Confirmed supply weapon failed to fire or animate a knife swing");
    };
    select(1, 0); attack(12);
    select(2, 1); attack(30);
    select(3, viewer::craftedSlot); attack(0);
    select(6, viewer::craftedSlot); attack(0);
    select(5, 1); attack(30);
    select(4, 0); attack(12);
    select(1, 0); attack(11);
    require(weapons.carriedWeapon(pistols[1]).value().loaded == 11 && weapons.carriedWeapon(pistols[2]).value().loaded == 12 &&
            weapons.carriedWeapon(smgs[0]).value().loaded == 29 && weapons.carriedWeapon(smgs[1]).value().loaded == 29,
            "Inventory snapshots mixed up the magazines of stowed guns");
    select(3, viewer::craftedSlot);
    Command drop;
    drop.slot = viewer::craftedSlot;
    drop.preserveEquippedSlot = true;
    drop.inventoryActions.push_back({Kind::DiscardEquipped, 0, ""});
    const auto unarmed = send(drop);
    require(unarmed.slot == viewer::punchSlot && unarmed.melee.enabled && !inventory.owns(knives[0]) &&
            inventory.owns(knives[1]) && inventory.owns(starter) && inventory.shortcutGround(knives[0]),
            "Discarding a knife must leave campaign fists usable and preserve both other knives");
    select(2, 1); attack(29);
    return copies;
}
void boardBasilicaTruck(Scene& scene,World& world,std::uint32_t id,std::size_t seat) {
    auto& player=const_cast<ServerPlayer&>(world.players().at(id));
    const auto start=scene.vehicles->pose(0);
    // The fixture supplies the cab approach in X/Z. Use the actual road
    // elevation here, since the campaign has already deployed the player.
    const auto spawn=scene.spawnEye;
    const auto enter=vehicle_fixture::approach(scene,seat);
    const auto door=scene.spawnEye;
    scene.spawnEye=spawn;
    const auto floor=scene.collision->walkingGroundAt(door.x,door.z,start.chassis.center.y-3,start.chassis.center.y);
    require(bool(floor),"No ground by the campaign truck door");
    player.controller.teleport({door.x,floor->height+.05f,door.z});
    vehicle_fixture::walk(world,id,enter);
    const auto seated=observed(world,id);
    require(seated.vehicle==0 && seated.seat==seat && !seated.vehicleClimb,
        seat==0 ? "Could not board the Basilica truck as driver" : "Could not board the Basilica truck as passenger");
}

void checkSeatedDeath(const Scene& scene,const ServerPlayer& player,std::size_t seat,const OperatorBody& body) {
    const auto& config=scene.vehicles->config(0);
    const auto fits=viewer::loadPlayerSeatFits(resourceRoot()/"assets/player/seats.json");
    const auto expected=viewer::vehiclePlayerSkinMatrices(scene.vehicles->pose(0),viewer::vehicleCabinEye(config,seat),
        fits.at(config.id),seat==0,player.camera.direction(),player.controller.lean());
    // Compare each simulated segment with the occupied vehicle rig, before
    // any physics step can move the newly released body.
    using namespace viewer::playerRig;
    const Side left(0),right(1);
    const int bones[]={pelvis,chest,head,left.arm,left.forearm,right.arm,right.forearm,
                       left.thigh,left.shin,right.thigh,right.shin};
    for (std::size_t i=0;i<body.parts.size();++i)
        for (int col=0;col<4;++col)
            require(glm::distance(body.parts[i][col],expected[bones[i]][col])<.002f,
                "Seated death changed the occupant's pose before the first physics tick");
}

void takeKnife(Scene& scene,ServerPlayer& player,std::uint64_t groundId,glm::vec3 feet) {
    for (const auto& [ref,container]:player.inventory.layout())
        for (int y=0;y<container.grid.height;++y)
            for (int x=0;x<container.grid.width;++x)
                if (scene.groundItems->take(groundId,player.inventory,player.weapons,{ref,x,y,0},feet)) return;
    throw std::runtime_error("Could not take the campaign knife into inventory");
}

void recoverDriver(const Options& options,const std::filesystem::path& directory,bool actualMap,
                   const std::string& run,viewer::ItemId knife) {
    Scene scene(options);
    if (!actualMap) fixture(scene);
    World world(scene,{true,"Campaign","",run,directory});
    const auto id=world.join("Rescue","host","replacement",true);
    const auto revision=world.missionStatus(id).revision;
    world.missionControl(id,{MissionAction::Ready,revision,true});
    world.missionControl(id,{MissionAction::Start,revision});
    require(world.missionStatus(id).running && !scene.vehicles->simulating(0),"Retry did not start with the truck parked");
    const auto frame=scene.vehicles->pose(0).chassis;
    const auto inside=[&](glm::vec3 worldPoint) {
        const auto p=glm::inverse(frame.rotation)*(worldPoint-frame.center);
        return std::abs(p.x)<.70f && p.y>-.14f && p.y<1.04f && p.z> -1.58f && p.z<-.465f;
    };
    for (int t=0;t<=300;++t) {
        if (t) world.step();
        if (t!=0 && t!=60 && t!=300) continue;
        const auto snapshot=world.snapshot(id);
        require(snapshot.fallen.size()==1,"Retry lost the seated body");
        const auto rig=viewer::playerSkeleton(snapshot.fallen.front().parts);
        require(inside(rig.tips[2]) && inside(glm::vec3(rig.bones[0][3])),
                "The cab forced the driver into the bed after loading");
        const auto drops=scene.groundItems->poses();
        require(std::count_if(drops.begin(),drops.end(),[&](const auto& pose) {
            return pose.entry.item.id()==knife && inside(pose.body.center);
        })==1,"Driver's knife was lost or dropped through the footwell");
    }
    // The ground grid and server pickup share the same 3D reach test.
    const auto feet=frame.center+frame.rotation*glm::vec3(-.96f,-viewer::vehiclePivotHeight,-.9f);
    const auto grid=scene.groundItems->nearby(feet);
    const auto entry=std::find_if(grid.begin(),grid.end(),[&](const auto& item){return item.item.id()==knife;});
    require(entry!=grid.end(),"Saved knife missing from ground inventory beside the cab");
    auto& rescuer=const_cast<ServerPlayer&>(world.players().at(id));
    takeKnife(scene,rescuer,entry->id,feet);
    require(rescuer.inventory.owns(knife) && !scene.groundItems->prop(entry->id),"Recovery duplicated or lost the knife");
}

void seatedReload(const Options& options,const std::filesystem::path& directory,bool actualMap) {
    CampaignSaves saves(directory);
    const auto run=saves.create("Truck crew");
    saves.complete(run.id,0);
    saves.complete(run.id,1);
    for (bool reopening:{false,true}) {
        Scene scene(options);
        if (!actualMap) fixture(scene);
        World world(scene,{true,"Campaign","",run.id,directory});
        const auto first=world.join("First","host","one",true);
        const auto driver=world.join("Driver","guest","two");
        const auto passenger=world.join("Passenger","guest","three");
        const auto revision=world.missionStatus(first).revision;
        if (reopening) require(world.missionStatus(first).paused,"A closed session must offer Resume");
        for (auto id:{first,driver,passenger}) world.missionControl(id,{MissionAction::Ready,revision,true});
        world.missionControl(first,{MissionAction::Start,revision});
        require(world.missionStatus(first).running,"Could not deploy the truck crew");
        if (!reopening) {
            boardBasilicaTruck(scene,world,first,0);
            world.missionControl(first,{MissionAction::Retreat,world.missionStatus(first).revision});
            boardBasilicaTruck(scene,world,passenger,1);
            boardBasilicaTruck(scene,world,driver,0);
            vehicle_fixture::drive(world,driver);
            require(observed(world,driver).driving,"Expected an active driver before closing");
            world.closeSession();
            require(world.missionStatus(first).paused,"Orderly shutdown lost the field positions");
            continue;
        }
        const auto owner=observed(world,driver), rider=observed(world,passenger);
        require(owner.vehicle==0 && owner.seat==0 && owner.driving &&
                rider.vehicle==0 && rider.seat==1 && !rider.driving,
            "Reopening must restore the driver and passenger in their own seats");
        require(observed(world,first).vehicle==noVehicle &&
                glm::distance(world.players().at(first).controller.feet(),scene.vehicles->pose(0).chassis.center)<5,
            "A previous driver reclaimed a teammate's seat or was sent back to HQ");
        const auto active=world.missionStatus(first).revision;
        world.missionControl(driver,{MissionAction::SaveAndExit,active});
        world.missionControl(first,{MissionAction::SaveAndExit,active-1});
        require(world.missionStatus(first).running && !world.savedAndExiting(),"Guest or stale exit ended the campaign");
        world.missionControl(first,{MissionAction::Retreat,active});
        const auto exit=[&] {
            world.missionControl(first,{MissionAction::SaveAndExit,world.missionStatus(first).revision});
        };
        // Block just this fixture's temporary output, leaving the last good checkpoint intact.
        const auto blocked=directory/(run.id+".run.tmp");
        std::filesystem::create_directory(blocked);
        exit();
        std::filesystem::remove(blocked);
        const auto pending=world.missionStatus(first);
        require(!world.savedAndExiting() && pending.savePending && pending.paused && pending.members.size()==3 &&
                world.missionStatus(driver).briefing,"A failed save must keep the whole team connected in briefing");
        exit();
        require(!world.savedAndExiting(),"Exit bypassed a failed save");
        world.missionControl(first,{MissionAction::RetrySave,pending.revision});
        require(!world.missionStatus(first).savePending && decodeCheckpoint(saves.read(run.id).checkpoint).positions.size()==3,
            "Retry saving lost a survivor");
        exit();
        require(world.savedAndExiting(),"The host could not exit after saving successfully");
    }
    viewer::ItemId knife = 0;
    {
        Scene scene(options);
        if (!actualMap) fixture(scene);
        World world(scene,{true,"Campaign","",run.id,directory});
        const auto id=world.join("Driver","guest","two",true);
        const auto revision=world.missionStatus(id).revision;
        world.missionControl(id,{MissionAction::Ready,revision,true});
        world.missionControl(id,{MissionAction::Start,revision});
        require(observed(world,id).driving,"Driver was not in the truck before death");
        auto& driver=const_cast<ServerPlayer&>(world.players().at(id));
        for (const auto& drop:scene.groundItems->poses()) if (drop.entry.item.prototype()=="hunting_knife") {
            knife=drop.entry.item.id();
            takeKnife(scene,driver,drop.entry.id,drop.body.center);
            break;
        }
        require(knife && driver.inventory.owns(knife),"Missing knife for the driver death fixture");
        Command drop;
        drop.sequence=driver.resolved+1;
        drop.movement.yawDegrees=driver.camera.yawDegrees();
        drop.preserveEquippedSlot=true;
        drop.inventoryActions={{viewer::InventoryDragActionKind::PickUp,knife,""},
                               {viewer::InventoryDragActionKind::DropGround,knife,""}};
        world.submit(id,Commands{{drop},0,{},world.snapshot(id).missionAttempt});
        // A newly connected driver buffers the first input packets.
        for (int tick=0;tick<6 && driver.resolved<drop.sequence;++tick) world.step();
        require(driver.resolved==drop.sequence,"Driver drop command was not processed");
        const auto grid=scene.groundItems->nearby(driver.controller.feet());
        const auto loose=std::find_if(grid.begin(),grid.end(),[&](const auto& item){return item.item.id()==knife;});
        require(!driver.inventory.owns(knife) && loose!=grid.end(),"Seated inventory drop missing from the ground grid");
        const auto cab=scene.vehicles->pose(0).chassis;
        const auto local=glm::inverse(cab.rotation)*(scene.groundItems->rootBody(loose->id)->pose.center-cab.center);
        require(local.y>-.14f && local.z<-.465f,"Inventory drop used the seated operator's virtual feet");
        takeKnife(scene,driver,loose->id,driver.controller.feet());
        driver.vitals.applyDamage(1,viewer::InjuryBodyPart::UpperTorso);
        world.step();
        const auto dead=world.snapshot(id);
        require(dead.fallen.size()==1 && dead.players.front().vehicle==noVehicle,"Driver death did not release its seat");
        checkSeatedDeath(scene,driver,0,dead.fallen.front());
        const auto disk=decodeCheckpoint(saves.read(run.id).checkpoint);
        require(disk.fallen.size()==1,"Saved checkpoint lost the driver");
        checkSeatedDeath(scene,driver,0,disk.fallen.front());
    }
    recoverDriver(options,directory,actualMap,run.id,knife);
}

Snapshot departForBasilica(Scene& scene,World& world,std::uint32_t id) {
    const auto& player=world.players().at(id);
    const auto start=scene.vehicles->pose(0).chassis.center;
    boardBasilicaTruck(scene,world,id,0);
    const auto attempt=world.snapshot(id).missionAttempt;
    Command drive;
    drive.sequence=vehicle_fixture::drive(world,id);
    drive.movement.forward=1;
    drive.preserveEquippedSlot=true;
    for (int tick=0;tick<120;++tick) {
        ++drive.sequence;
        world.submit(id,Commands{{drive},0,ReplicationView{player.camera.position()},attempt});
        world.step();
    }
    auto moving=world.snapshot(id);
    require(world.missionStatus(id).running && survivorIn(moving,id).driving && player.replicationView &&
        glm::distance(start,scene.vehicles->pose(0).chassis.center)>3,
        "Basilica mission stopped or lost its driver on departure");
    return moving;
}

void reconnectDriver(World& world,std::uint32_t driver,const Snapshot& moving) {
    // Drop a queued acceleration, then simulate the two resets made by the
    // runtime on interruption and on binding the replacement connection.
    Command throttle;
    throttle.sequence=survivorIn(moving,driver).resolved+1;
    throttle.movement.forward=1;
    world.submit(driver,Commands{{throttle},moving.tick,{},moving.missionAttempt});
    world.interruptConnection(driver);
    world.step();
    const auto braking=world.snapshot(driver);
    const auto& unattended=survivorIn(braking,driver);
    require(braking.missionAttempt==moving.missionAttempt && braking.missionRevision==moving.missionRevision &&
        world.missionStatus(driver).running && braking.vehicles.size()==1 && braking.vehicles.front().brakeLights &&
        unattended.driving && !unattended.resolved,
        "Connection loss failed to brake the truck and reserve the driver seat");
    world.interruptConnection(driver);
    for (std::uint64_t sequence=1;sequence<=6;++sequence) {
        throttle.sequence=sequence;
        world.submit(driver,Commands{{throttle},0,{},moving.missionAttempt});
        world.step();
    }
    const auto active=world.snapshot(driver);
    const auto& resumed=survivorIn(active,driver);
    require(resumed.resolved>0 && resumed.resolved<=throttle.sequence && resumed.vehicle==0 &&
        resumed.seat==0 && resumed.driving && active.vehicles.size()==1 && !active.vehicles.front().brakeLights &&
        world.missionStatus(driver).running,"Reconnected driver could not resume with fresh input");
}

void passengerLoss(Scene& scene,World& world,std::uint32_t driver) {
    const auto spawn=world.players().at(driver).controller.feet();
    const auto guest=world.join("Late passenger");
    world.missionControl(guest,{MissionAction::Ready,world.missionStatus(guest).revision,true});
    boardBasilicaTruck(scene,world,guest,1);
    const auto moving=departForBasilica(scene,world,driver);
    reconnectDriver(world,driver,moving);
    const auto rider=observed(world,guest);
    require(rider.vehicle==0 && rider.seat==1 && !rider.driving,"Passenger lost their seat on departure");

    auto& vitals=const_cast<ServerPlayer&>(world.players().at(guest)).vitals;
    vitals.applyDamage(.25f,viewer::InjuryBodyPart::UpperTorso);
    world.step();
    require(world.missionStatus(driver).running && vitals.health()>0 && vitals.health()<1,
        "A nonlethal passenger injury ended the mission");
    vitals.applyDamage(vitals.health(),viewer::InjuryBodyPart::UpperTorso);
    require(vitals.health()==0,"Final passenger hit did not deplete remaining health");
    world.step();
    const auto failed=world.missionStatus(driver);
    const auto bodies=world.snapshot(guest).fallen;
    require(bodies.size()==1,"Passenger death did not create one body");
    checkSeatedDeath(scene,world.players().at(guest),1,bodies.front());
    roundtrip(failed);
    require(failed.briefing && !failed.running && failed.completed==2 && !failed.finished &&
        failed.notice.find("Operator lost")!=std::string::npos && world.missionStatus(guest).notice==failed.notice,
        "Passenger death did not explain the failed attempt to both players");
    require(!failed.hint.empty() && failed.hint==campaignConfig().missions[2].failureDebriefing &&
            world.missionStatus(guest).hint==failed.hint,
        "The driver and fallen passenger must get the same Basilica debriefing");
    require(failed.members.size()==2 && std::none_of(failed.members.begin(),failed.members.end(),
        [](const auto& member){return member.ready || member.deployed;}),
        "A survivor stayed deployed or ready after the team failed");
    for (const auto id:{driver,guest}) {
        const auto state=observed(world,id);
        require(state.vehicle==noVehicle && state.seat==noVehicleSeat && !state.driving,
            "Failure left a survivor in the truck");
        world.missionControl(id,{MissionAction::Ready,failed.revision,true});
    }
    world.missionControl(driver,{MissionAction::Start,failed.revision,false});
    require(!world.missionStatus(driver).running && world.missionStatus(guest).members.back().dead,
        "Ready resurrected a dead passenger");
    world.missionControl(guest,{MissionAction::ChooseOperator,failed.revision,true,"replacement","Rider"});
    world.missionControl(driver,{MissionAction::Start,failed.revision,false});
    world.step();
    const auto recovered=observed(world,guest);
    const auto returning=observed(world,driver);
    require(!failed.paused && returning.vehicle==noVehicle && !returning.driving &&
            glm::distance(world.players().at(driver).controller.feet(),spawn)<5,
        "After a death the surviving driver must retry on foot at the mission start");
    require(world.missionStatus(guest).running && world.missionStatus(guest).notice.empty() &&
        world.snapshot(guest).missionAttempt==moving.missionAttempt+1 && recovered.health==1 &&
        !recovered.damageEvents && recovered.vehicle==noVehicle && scene.groundItems->count()==6,
        "Replacement was not healthy or retry duplicated the Basilica kits");
    world.leave(guest);
    world.missionControl(driver,{MissionAction::Retreat,world.missionStatus(driver).revision});
    require(world.missionStatus(driver).hint.empty(),"A retreat repeated the previous failure debriefing");
    world.missionControl(driver,{MissionAction::Reset,world.missionStatus(driver).revision});
    auto revision=world.missionStatus(driver).revision;
    world.missionControl(driver,{MissionAction::Ready,revision,true});
    world.missionControl(driver,{MissionAction::Start,revision});
    world.step();
}

void retryBasilicaDrive(Scene& scene,World& world,std::uint32_t id) {
    const auto& player=world.players().at(id);
    const auto start=scene.vehicles->pose(0);
    const auto moving=departForBasilica(scene,world,id);
    world.missionControl(id,{MissionAction::Retreat,moving.missionRevision,false});
    const auto held=world.missionStatus(id);
    require(held.onHold && scene.vehicles->pose(0).chassis.center!=start.chassis.center,
        "Retreat reset the truck");
    world.missionControl(id,{MissionAction::Reset,held.revision});
    const auto briefing=world.missionStatus(id);
    require(briefing.briefing && briefing.completed==2,"Resetting the moving truck advanced the campaign");
    world.missionControl(id,{MissionAction::Ready,briefing.revision,true});
    world.missionControl(id,{MissionAction::Start,briefing.revision,false});
    world.step();
    const auto retry=world.snapshot(id);
    const auto& onFoot=survivorIn(retry,id);
    require(world.missionStatus(id).running && retry.missionAttempt==moving.missionAttempt+1 &&
        onFoot.vehicle==noVehicle && onFoot.seat==noVehicleSeat && !onFoot.driving &&
        scene.vehicles->pose(0).chassis.center==start.chassis.center && !scene.vehicles->simulating(0),
        "Reset failed to separate the driver and restore the parked truck");
    require(!player.replicationView,"Retry retained the driver's old camera for visibility");
}

void bleedOutAtExtraction(World& world,ServerPlayer& leader,ServerPlayer& friendPlayer,std::uint32_t id) {
    const auto checkpoint=world.missionStatus(id).extraction;
    leader.controller.teleport(checkpoint);
    friendPlayer.controller.teleport(checkpoint+glm::vec3(1,0,0));
    // Both players reach the goal alive, but the next simulation tick is
    // enough to bleed out before the server decides whether to save.
    auto& vitals=friendPlayer.vitals;
    vitals.attributes().setHealthRegeneration(0);
    vitals.applyDamage(std::nextafter(1.f,0.f),viewer::InjuryBodyPart::LeftForearm);
    require(vitals.health()>0 && vitals.bleeding(),"Expected a living survivor at the checkpoint");
    world.step();
    const auto failed=world.missionStatus(id);
    require(vitals.health()==0 && vitals.damageEvents()==1 && vitals.healthState().bloodLoss()>0,
            "The survivor should bleed out without another direct hit");
    require(failed.briefing && !failed.running && failed.completed==0 && failed.notice.find("Operator lost")!=std::string::npos,
            "Extraction won over a death during the same tick");
    require(!failed.hint.empty() && failed.hint==campaignConfig().missions[0].failureDebriefing &&
            failed.description==campaignMissionBriefing(0),"Escape failure lost the advice or the original orders");
}

void retryAfterInputLoss(World& world, std::uint32_t id, Prediction& client, const viewer::CollisionWorld& collision) {
    // Only the first packet of a full window reaches the server. Its
    // acknowledgement is lost too, so the client first sees it on redeployment.
    const auto attempt=world.snapshot(id).missionAttempt;
    const auto first=client.advance({},collision);
    auto packet=client.commandsToSend();
    packet.missionAttempt=attempt;
    for (std::size_t i=1;i<Prediction::commandLimit;++i) client.advance({},collision);
    world.step();
    client.reconcile(observed(world,id),collision);
    require(client.outstanding()==Prediction::commandLimit,"Same-attempt snapshot dropped unacknowledged commands");
    rejects([&] { client.advance({},collision); });

    world.missionControl(id,{MissionAction::Abandon,world.missionStatus(id).revision,false});
    world.submit(id,packet);
    world.step();
    const auto revision=world.missionStatus(id).revision;
    world.missionControl(id,{MissionAction::Ready,revision,true});
    world.missionControl(id,{MissionAction::Start,revision,false});
    const auto retry=world.snapshot(id);
    const auto& spawn=survivorIn(retry,id);
    require(retry.missionAttempt!=attempt && spawn.resolved==first.sequence,"Retry lost the briefing acknowledgement");
    client.discardPending();
    auto invalid=spawn;
    invalid.resolved=client.nextSequence(); // Never issued, even in the previous attempt.
    rejects([&] { client.reconcile(invalid,collision); });
    invalid.resolved=0; // Earlier than the last confirmed walk.
    rejects([&] { client.reconcile(invalid,collision); });
    client.reconcile(spawn,collision);
    require(client.outstanding()==0 && client.nextSequence()==spawn.resolved+1,"Lost commands left a gap on retry");

    // Lose the first new packet as well. The next batch must recover its
    // one-shot toggle exactly once, even when the batch is duplicated.
    Command prone;
    prone.movement.toggleProne=true;
    client.advance(prone,collision);
    world.step();
    client.reconcile(observed(world,id),collision);
    client.advance({},collision);
    client.advance({},collision);
    auto resend=client.commandsToSend();
    resend.missionAttempt=retry.missionAttempt;
    world.submit(id,resend);
    world.submit(id,resend);
    for (int tick=0;tick<6;++tick) world.step();
    const auto state=observed(world,id);
    client.reconcile(state,collision);
    require(!client.outstanding() && state.resolved==spawn.resolved+3 && state.movement.proneRequested,
            "Retry lost or repeated a retransmitted prone toggle");
}

void lobby(Scene& scene) {
    scene.campaignMode=false;
    World world(scene,{true,"Fixture mission","Wait for the team",{},{}});
    const auto a=world.join("Leader"), b=world.join("Friend");
    const auto before=world.players().at(a).controller.feet();
    for (int i=0;i<10;++i) world.step();
    require(world.missionStatus(a).briefing && world.players().at(a).controller.feet()==before &&
        world.players().at(a).vitals.health()==1,"Briefing advanced player simulation");
    auto revision=world.missionStatus(a).revision;
    world.missionControl(a,{MissionAction::Ready,revision,true});
    world.missionControl(a,{MissionAction::Start,revision,false});
    require(!world.missionStatus(a).running,"Leader started without all players ready");
    world.missionControl(b,{MissionAction::Ready,revision,true});
    world.missionControl(b,{MissionAction::Start,revision,false});
    require(!world.missionStatus(a).running,"Guest started the mission");
    world.missionControl(a,{MissionAction::Start,revision,false});
    require(!world.missionStatus(a).briefing,"Ready team did not deploy");
    const auto late=world.join("Late arrival");
    require(world.missionStatus(late).briefing && !world.players().at(late).deployed,"Late join bypassed briefing");
    world.missionControl(late,{MissionAction::Ready,world.missionStatus(late).revision,true});
    require(!world.missionStatus(late).briefing,"Late join could not deploy");
    world.missionControl(a,{MissionAction::Abandon,revision,false});
    require(world.missionStatus(a).running,"Stale abandon crossed attempts");
    // Hold back the final gameplay packet until after the next deployment.
    Prediction client;
    const auto first=world.snapshot(b);
    client.reconcile(survivorIn(first,b),*scene.collision);
    Command signal;
    signal.signal=SignalKind::Backup;
    client.advance(signal,*scene.collision);
    auto stale=client.commandsToSend();
    stale.missionAttempt=first.missionAttempt;
    world.missionControl(b,{MissionAction::Abandon,world.missionStatus(b).revision,false});
    require(world.missionStatus(a).briefing && !world.missionStatus(a).running,"Abandon disconnected instead of briefing");
    world.leave(a);
    require(world.missionStatus(b).coordinator==b,"Leader did not transfer on disconnect");
    roundtrip(world.missionStatus(b));
    revision=world.missionStatus(b).revision;
    world.missionControl(b,{MissionAction::Ready,revision,true});
    world.missionControl(late,{MissionAction::Ready,revision,true});
    world.missionControl(b,{MissionAction::Start,revision,false});
    require(world.missionStatus(b).running,"Briefing retry did not restart the mission");
    const auto retry=world.snapshot(b);
    require(retry.missionAttempt!=first.missionAttempt,"Retry did not change mission attempt");
    client.discardPending();
    client.reconcile(survivorIn(retry,b),*scene.collision);
    world.submit(b,stale);
    auto untagged=stale;
    untagged.missionAttempt=0;
    world.submit(b,untagged);
    require(world.players().at(b).pending.empty(),"Delayed gameplay input crossed a mission retry");

    // Fill the normal startup buffer with fresh input and let the server drain it.
    Command walk;
    walk.preserveEquippedSlot=true;
    walk.movement.forward=1;
    for (int tick=0;tick<3;++tick) client.advance(walk,*scene.collision);
    auto fresh=client.commandsToSend();
    fresh.missionAttempt=retry.missionAttempt;
    world.submit(b,fresh);
    world.submit(b,stale); // Duplicate after the new attempt has reused the sequence.
    for (int tick=0;tick<6;++tick) world.step();
    const auto moved=observed(world,b);
    client.reconcile(moved,*scene.collision);
    require(client.outstanding()==0,"Retry stopped acknowledging input after a delayed command from the previous attempt");
    const auto delta=moved.movement.feet-survivorIn(retry,b).movement.feet;
    require(glm::length(glm::vec2(delta.x,delta.z))>0,"Acknowledged walk failed to move the player after retry");
    require(world.snapshot(b).signals.empty(),"Retry replayed a previous attempt's signal");

    world.leave(late);
    retryAfterInputLoss(world,b,client,*scene.collision);
}
}
int main(int argc,char** argv) {
    try {
        require(argc>=3,"Expected map and isolated save directory");
        if (argc == 4 && std::string(argv[3]) == "--trace-encounter") {
            traceEncounter(argv[1], argv[2]);
            std::cout << "GD_CAMPAIGN_TRACE=" << GD_CAMPAIGN_TRACE << '\n';
            return 0;
        }
        checkpointHealth();
        checkpointVersions();
        checkpointWindows();
        saveManagement(argv[2]);
        CampaignSaves saves(argv[2]);
        auto run=saves.create("Friday group <&>");
        auto other=saves.create("Friday group <&>");
        require(run.id!=other.id && saves.read(run.id).completed==0,"Runs are not independent");
        rejects([&] { saves.read("../outside"); });
        rejects([&] { saves.complete(run.id,1); });
        run=saves.complete(run.id,0);
        require(saves.read(other.id).completed==0 && saves.read(run.id).completed==1,"Save progress leaked between groups");
        rejects([&] { saves.complete(run.id,0); });
        run=saves.create("Mission integration");
        Options options; options.map=argc>3?argv[3]:argv[1]; options.campaignMode=true;
        if (argc==3) options.zombieAssets=TEST_ZOMBIE_MODEL;
        options.trees=options.forests=argc>3; options.birds=false; options.dogCount=0;
        options.zombieCount=campaignConfig().slots;
        if (argc==3) {
            savedInteriorDoors(options,std::filesystem::path(argv[2])/"interior-doors");
            savedInteriorContents(options,std::filesystem::path(argv[2])/"interior-contents");
        }
        if (argc==3) savedWeaponCooldowns(options,std::filesystem::path(argv[2])/"weapon-cooldowns");
        if (argc==3) campaignCalendar(options,std::filesystem::path(argv[2])/"calendar");
        if (argc==3) resumedStarts(options,std::filesystem::path(argv[2])/"return-positions");
        furnishedStarts(options,std::filesystem::path(argv[2])/"furnished-starts",argc>3);
        seatedReload(options,std::filesystem::path(argv[2])/"seated-reload",argc>3);
        CharacterAppearance look;
        look.rgb.assign(characterTextureBytes,123);
        look.base=viewer::dye(0x10acbf);
        look.ink=viewer::dye(0x234567);
        look.outfit=viewer::defaultCharacterOutfit();
        (*look.outfit)[viewer::ClothingSlot::Upper]=viewer::ClothingItem(*viewer::clothingStyle("rugby"));
        (*look.outfit)[viewer::ClothingSlot::Upper].colors[1]=viewer::dye(0xee2973);
        const auto encodedLook=std::make_shared<const std::vector<std::uint8_t>>(encodeCharacterAppearance(look));
        {
            Scene scene(options);
            if (argc<=3) fixture(scene);
            World world(scene,{true,"Campaign","",run.id,argv[2]});
            const auto a=world.join("Leader","host","one",true),b=world.join("Friend","guest","two");
            const auto start=[&] {
                const auto revision=world.missionStatus(a).revision;
                world.missionControl(a,{MissionAction::Ready,revision,true});
                world.missionControl(b,{MissionAction::Ready,revision,true});
                world.missionControl(a,{MissionAction::Start,revision,false});
                const auto status=world.missionStatus(a);
                if (!status.running) throw std::runtime_error(status.notice);
                roundtrip(status);
                roundtrip(world.snapshot(a));
                roundtrip(world.snapshot(b));
            };
            start();
            require(scene.groundItems->count()==10,"Two players need axes, paint and three nearby guns each");
            const auto living=[&] {
                return std::size_t(std::count_if(scene.zombies.instances.begin(),scene.zombies.instances.end(),
                    [](const auto& z){return !z.removed;}));
            };
            const auto outdoors=campaignConfig().missions[0].zombies.count(2);
            require(living()==outdoors+8,"Two players need eight house residents and the shared outdoor population");
            for (const auto& [id,player]:world.players()) {
                const auto state=observed(world,id);
                require(state.slot==viewer::craftedSlot && state.equippedCrafted() &&
                        state.equippedCrafted()->prototype=="hunting_knife" && state.equippedCrafted()->id==state.equippedItem &&
                        state.inventoryState && state.inventoryState->items.size()==1 &&
                        state.inventoryState->hotbar[1]==state.equippedItem && !state.weaponSwitchRemaining,
                        "The first gameplay snapshot must have the knife drawn and bound to 1");
                require(player.inventory.hotbar()[0]==viewer::Shortcut::forSkill("punch") && player.weapons.state(viewer::punchSlot).owned &&
                        player.inventory.hotbar()[7]==viewer::Shortcut::forSkill("kick") && player.weapons.state(viewer::kickSlot).owned,
                        "A campaign player must still be able to punch and kick");
            }
            const auto houseA=scene.floorplans->footprints().find(world.players().at(a).controller.feet());
            const auto houseB=scene.floorplans->footprints().find(world.players().at(b).controller.feet());
            require(houseA && houseB && houseA!=houseB,"Players did not spawn in separate houses");
            const auto retreatFeet=world.players().at(b).controller.feet();
            const auto originalKnife=world.players().at(b).inventory.hotbar()[1].item;
            world.missionControl(b,{MissionAction::Retreat,world.missionStatus(b).revision});
            const auto late=world.join("Late survivor","another-library","two");
            world.missionControl(late,{MissionAction::Ready,world.missionStatus(late).revision,true});
            const auto arrival=observed(world,late);
            const auto thirdHouse=scene.floorplans->footprints().find(arrival.movement.feet);
            require(thirdHouse && thirdHouse!=houseA && thirdHouse!=houseB && arrival.equippedCrafted() &&
                    arrival.equippedCrafted()->prototype=="hunting_knife" && arrival.equippedItem!=originalKnife &&
                    arrival.inventoryState && arrival.inventoryState->hotbar[1]==arrival.equippedItem,
                "A late arrival needs an unused house and their own drawn knife while a teammate is in briefing");
            require(world.players().at(late).deployed && scene.groundItems->count()==15 && living()==outdoors+12,
                "Late join resized the shared groups or lost personal setup");
            const auto issued=saves.read(run.id).lastItemId;
            world.missionControl(b,{MissionAction::Ready,world.missionStatus(b).revision,true});
            const auto& back=world.players().at(b);
            require(back.deployed && glm::distance(back.controller.feet(),retreatFeet)<.01f &&
                    back.inventory.owns(originalKnife) && back.inventory.items().size()==1 &&
                    world.players().at(late).controller.feet()==arrival.movement.feet &&
                    saves.read(run.id).lastItemId==issued && scene.groundItems->count()==15 && living()==outdoors+12,
                "Rejoining changed a survivor's position, issued equipment or activated another house");
            world.leave(late);
            // Keep the campaign loadout and isolate the input and animation
            // sequence from interruptions by the house horde.
            for (std::size_t actor = 0; actor < scene.zombies.instances.size(); ++actor)
                scene.zombies.setInteriorSleeping(actor, true);
            auto& players=const_cast<std::map<std::uint32_t,ServerPlayer>&>(world.players());
            unarmedCombat(world, a, players.at(a));
            const auto send=[&](std::uint32_t id,MissionAction action) {
                world.missionControl(id,{action,world.missionStatus(id).revision});
            };
            const auto retreat=[&] {
                send(a,MissionAction::Retreat);
                require(world.missionStatus(a).briefing && !world.missionStatus(b).briefing,
                    "Retreat interrupted another player");
                send(b,MissionAction::Retreat);
                const auto held=world.missionStatus(a);
                if (!held.onHold || held.savePending) throw std::runtime_error("Holding mission: "+held.notice);
                require(!held.paused && decodeCheckpoint(saves.read(run.id).checkpoint).positions.empty(),
                    "A full retreat must discard all return positions");
            };
            const auto priorGear=scene.groundItems->count();
            const auto starter=players.at(a).inventory.hotbar()[1].item;
            // Visiting the houses after deployment also issued furniture.
            const auto initialSerial=scene.groundItems->instances().lastSerial();
            players.at(a).vitals.applyDamage(.12f,viewer::InjuryBodyPart::LeftForearm);
            const auto injury=players.at(a).vitals.health();
            retreat();
            send(b,MissionAction::Reset);
            require(world.missionStatus(a).onHold && saves.read(run.id).completed==0,"Guest reset a campaign");
            const auto change=[&](std::uint32_t id,const std::string& op) {
                world.missionControl(id,{MissionAction::ChooseOperator,world.missionStatus(id).revision,false,op,op});
            };
            change(a,"alternate");
            require(players.at(a).vitals.health()==1,"Replacement inherited injuries");
            change(a,"one");
            require(players.at(a).vitals.health()==injury,"Standing down healed a wounded operator");
            start();
            require(players.at(a).vitals.health()==injury,"Retry healed wounds");
            require(scene.groundItems->count()==priorGear && players.at(a).inventory.owns(starter) &&
                    saves.read(run.id).lastItemId==initialSerial,"Retry reissued starting equipment");
            world.setAppearance(b,encodedLook);
            bleedOutAtExtraction(world,players.at(a),players.at(b),a);
            require(saves.read(run.id).completed==0,"A death at extraction advanced the saved checkpoint");
            require(world.snapshot(b).fallen.size()==1,"Missing operator ragdoll at the checkpoint");
            change(b,"three");
            require(!players.at(b).appearance && world.snapshot(b).fallen.front().appearance==encodedLook,
                "Switching operators replaced a fallen operator's appearance");
            change(b,"two");
            require(world.missionStatus(b).operatorId=="three","A player could reselect a dead operator");
            const auto priorDrops=scene.groundItems->count();
            const auto beforeReplacement=scene.groundItems->instances().lastSerial();
            start();
            const auto retry=observed(world,b);
            require(retry.equippedCrafted() && retry.equippedCrafted()->prototype=="hunting_knife" &&
                saves.read(run.id).lastItemId==beforeReplacement+1 && scene.groundItems->count()==priorDrops,
                "A new operator needs a fresh knife without restocking an occupied house");
            require(retry.health==1 && !retry.damageEvents && retry.medical && retry.medical->injuries().empty() &&
                retry.attributes.baseStats().healthRegeneration==viewer::PlayerAttributes::defaults.healthRegeneration,
                "The next deployment inherited the previous attempt's injuries or regeneration");
            const auto extract=world.missionStatus(a).extraction;
            players.at(a).controller.teleport(extract); world.step();
            require(world.missionStatus(a).running,"Mission completed with only one survivor extracted");
            players.at(b).controller.teleport(extract+glm::vec3(1,0,0)); world.step();
            if (!world.missionStatus(a).choosingVictory || saves.read(run.id).completed!=1)
                throw std::runtime_error("Extraction did not persist campaign progress: "+world.missionStatus(a).notice);
            const auto atExtraction=world.snapshot(a).worldTick();
            world.step();
            require(world.snapshot(a).worldTick()==atExtraction,"Victory decisions advanced the suspended field");
            send(b,MissionAction::KeepPlaying);
            send(a,MissionAction::AcceptVictory);
            require(world.missionStatus(a).completed==1 && world.missionStatus(b).completed==0 &&
                world.missionStatus(a).canReturn && !world.missionStatus(b).choosingVictory,
                "Personal victory choices did not keep the field live");
            send(b,MissionAction::Recall);
            require(!world.missionStatus(b).recallSeconds,"Non-owner started recall");
            send(a,MissionAction::Recall);
            require(world.missionStatus(b).recallSeconds && !world.missionStatus(a).canReturn,"Recall was not announced");
            send(a,MissionAction::CancelRecall);
            send(a,MissionAction::ReturnToField);
            require(!world.missionStatus(a).briefing,"Could not return to ongoing field");
            send(a,MissionAction::AcceptVictory);
            world.missionControl(a,{MissionAction::Ready,world.missionStatus(a).revision,true});
            send(a,MissionAction::Recall);
            world.step(std::chrono::steady_clock::now()+std::chrono::seconds(61));
            require(!world.missionStatus(a).running && world.missionStatus(b).briefing &&
                    players.at(a).missionReady && !players.at(b).missionReady && saves.read(run.id).completed==1,
                    "Timed recall changed the waiting team or started the next mission");
            const auto prior=scene.groundItems->totalCount();
            const auto victoryTime=decodeCheckpoint(saves.read(run.id).checkpoint).elapsedTicks;
            world.step();
            start();
            require(victoryTime>0 && world.snapshot(a).worldTick()==victoryTime,
                    "The next mission changed the time saved at victory");
            const auto supplySpawn=players.at(a).controller.feet();
            require(scene.vehicles->count()==1 && scene.vehicles->config(0).id=="japanese_kei_truck_1990s","Supply mission did not create kei truck");
            constexpr auto dropsPerRun=9+9+36;
            require(scene.groundItems->totalCount()==prior+dropsPerRun,"Supply mission needs nine crates, lids and 36 supplies");
            viewer::GroundItems replica(std::make_shared<viewer::PhysicsWorld>(),true);
            Snapshot cache;
            cache.groundItems=captureGround(*scene.groundItems,world.missionStatus(a).target);
            const auto packet=encode(cache);
            applyGround(replica,scene.initialInventory,std::get<Snapshot>(decode(packet.data(),packet.size())).groundItems);
            const auto received=replica.poses();
            require(received.size()==26 && std::count_if(received.begin(),received.end(),[](const auto& pose) {
                const auto& entry=pose.entry;
                return entry.item.gameplay().isHEGrenade() && entry.weapon && entry.weapon->loaded==1 && !entry.quantity;
            })==6,"Replica lost a supply item or merged individual grenades");
            for (const std::string crate:{"supply_firearms_crate","supply_ammo_crate","supply_gear_crate"}) {
                for (bool lid:{false,true}) {
                    const auto id=lid ? crate+"_lid" : crate;
                    const auto found=std::find_if(received.begin(),received.end(),[&](const auto& pose) {
                        return pose.entry.item.prototype()==id;
                    });
                    require(found!=received.end(),"Replica lost a supply crate or its loose lid");
                    const auto& item=found->entry.item;
                    const auto& parts=item.inventory().model.parts;
                    require(!item.custom() && item.hasTag("furniture") && item.hasTag(lid?"crate_lid":"crate") &&
                            parts.size()==(lid?1u:5u) && std::all_of(parts.begin(),parts.end(),[](const auto& part) {
                                return part.shape==viewer::ItemModelShape::Box && part.massKg && *part.massKg>0;
                            }),"Supply furniture must resolve weighted boxes from the item catalog");
                }
            }
            require(world.missionStatus(a).running,"Supply mission completed before collection");
            const auto supply=world.missionStatus(a);
            for (const auto& pose:scene.groundItems->poses())
                if (pose.entry.item.prototype()=="supply_firearms_crate" && glm::distance(pose.body.center,supply.target)<10)
                    players.at(a).controller.teleport(besideCrate(scene,pose.body.center));
            const auto personalPosition=players.at(a).controller.feet();
            send(a,MissionAction::Retreat);
            require(world.missionStatus(a).rejoining && !world.missionStatus(b).briefing,
                "A personal retreat must leave the field active");
            world.missionControl(a,{MissionAction::Ready,world.missionStatus(a).revision,true});
            require(!world.missionStatus(a).briefing &&
                    glm::distance(players.at(a).controller.feet(),personalPosition)<.01f,
                "Rejoining a running mission lost the operator's position by the supply crates");
            world.missionControl(a,{static_cast<MissionAction>(3),supply.revision,false});
            require(scene.groundItems->totalCount()==prior+dropsPerRun,"The retired shortcut collected supplies");
            roundtrip(world.snapshot(a));
            const auto previousCache=collectAndUseSupplies(world,a,players.at(a),scene,true);
            const auto cacheSerial=scene.groundItems->instances().lastSerial();
            require(scene.groundItems->totalCount()==prior+dropsPerRun-6,"The server did not collect six individual firearms");
            checkLootedSnapshot(world.snapshot(a),a);
            auto& controller=players.at(a).controller;
            const auto seat=viewer::VehicleAccess{}.movement(*scene.vehicles,{0,0},controller,0).feet;
            controller.teleport(seat);
            retreat();
            start();
            require(glm::distance(controller.feet(),supplySpawn)<5 && observed(world,a).vehicle==noVehicle &&
                glm::distance(scene.vehicles->pose(0).chassis.center,seat)<5,
                "Retry must deploy at the mission start and leave the supply truck in the field");
            require(scene.vehicles->count()==1 && scene.groundItems->totalCount()==prior+dropsPerRun-6 &&
                players.at(a).inventory.items().size()==7 && saves.read(run.id).lastItemId==cacheSerial,
                "Retry duplicated supply equipment");
            retreat();
            send(a,MissionAction::Reset);
            require(world.snapshot(a).worldTick()==victoryTime,"Mission reset did not restore the time at victory");
            require(!world.missionStatus(a).onHold && players.at(a).inventory.items().size()==1 &&
                players.at(a).inventory.owns(starter) && saves.read(run.id).lastItemId==cacheSerial &&
                players.at(a).vitals.health()<1 && saves.read(run.id).completed==1,
                "Reset did not roll back to mission start");
            start();
            require(scene.groundItems->totalCount()==prior+dropsPerRun,"Reset did not restore the looted crate");
            const auto supplies=collectAndUseSupplies(world, a, players.at(a), scene);
            require(saves.read(run.id).lastItemId==cacheSerial+dropsPerRun,"Reset did not allocate a fresh cache");
            for (const auto& [prototype,ids]:previousCache) for (const auto& id:ids)
                require(!players.at(a).inventory.owns(id),"Reset reused an earlier supply ID");
            const auto& sparePistol=supplies.at("pistol").at(2);
            const auto& smg=supplies.at("submachine_gun").at(0);
            auto truck=scene.vehicles->pose(0);
            const auto hq=supply.extraction;
            const auto truckObjective=world.missionStatus(a).objective;
            require(hq!=extract && truckObjective=="Return truck to field HQ   /   0/2 home",
                "The objective must show the truck destination and team progress");
            // Have the second operator keep a medical stack for the Basilica.
            auto& friendPlayer=players.at(b);
            const auto yard=scene.groundItems->poses();
            for (const auto& pose:yard) {
                if (pose.entry.item.prototype()!="advanced_bandage" || pose.entry.quantity!=6) continue;
                // Supplies can settle off-center, putting the approach inside the loose lid.
                friendPlayer.controller.teleport(besideCrate(scene,supplyCrate(yard,pose.body.center).body.center));
                const auto place=viewer::pickupPlacement(friendPlayer.inventory,pose.entry.item,pose.entry.quantity);
                require(place && scene.groundItems->take(pose.entry.id,friendPlayer.inventory,friendPlayer.weapons,
                    *place,friendPlayer.controller.feet()),"Could not take dressing packs from the fenced yard");
            }
            world.step();
            require(friendPlayer.inventory.hasTag("advanced_bandage") && world.missionStatus(a).objective==truckObjective,
                "Taking yard supplies must affect the operator's inventory without changing the objective");
            const auto displacement=hq+glm::vec3(0,1,0)-truck.chassis.center;
            truck.chassis.center+=displacement;
            for (auto& wheel:truck.wheels) wheel[3]+=glm::vec4(displacement,0);
            scene.vehicles->setPose(0,truck,{});
            players.at(a).controller.teleport(hq); players.at(b).controller.teleport(hq+glm::vec3(1,0,0));
            world.step();
            require(world.missionStatus(a).victory && saves.read(run.id).completed==2,
                "Leaving supplies behind prevented truck extraction");
            send(b,MissionAction::AcceptVictory);
            send(a,MissionAction::KeepPlaying);
            const auto before=scene.groundItems->count();
            const auto carried=players.at(a).inventory.items().size();
            require(carried==20 && players.at(a).weapons.slot()==1,"Death fixture needs an equipped SMG");
            // Temporary hand mode can hold a physical preview while a gun is
            // equipped. The preview still reserves its original inventory slot.
            auto& survivor=players.at(a);
            require(survivor.handInventory.begin(sparePistol),"Could not retrieve the stowed pistol");
            survivor.handInventory.update(10,survivor.camera,survivor.interaction,*scene.boxes,
                *scene.groundItems,survivor.weapons,*scene.collision);
            const auto grip=survivor.interaction.heldProp();
            const auto* pistol=grip ? scene.groundItems->find(*grip) : nullptr;
            require(pistol && survivor.inventory.held() && scene.groundItems->count()==before+1,
                "Death fixture did not establish the physical hand reservation");
            const auto pistolId=pistol->id;
            players.at(a).vitals.applyDamage(1,viewer::InjuryBodyPart::UpperTorso);
            world.step();
            const auto drops=scene.groundItems->poses();
            require(drops.size()==before+carried && players.at(a).inventory.items().empty() &&
                std::count_if(drops.begin(),drops.end(),[&](const auto& pose) {
                    return pose.entry.item.id()==smg && pose.entry.weapon && pose.entry.weapon->loaded==28;
                })==1,"Death duplicated or lost the equipped weapon, its ammo or a carried item");
            require(!survivor.handInventory.active() && !survivor.interaction.heldProp() &&
                std::count_if(drops.begin(),drops.end(),[&](const auto& pose) {
                    return pose.entry.id==pistolId && pose.entry.item.id()==sparePistol &&
                           pose.entry.weapon && pose.entry.weapon->loaded==12;
                })==1,"Death must release the original held pistol and preserve its magazine");
            world.step();
            // The first casualty lies outside the 100 m replication radius
            // at HQ. Observe from between the two sites to see both bodies.
            require(world.snapshot(a).fallen.size()==1,"Distant rail bridge casualty replicated at HQ");
            survivor.controller.teleport((extract+hq)*.5f);
            require(scene.groundItems->count()==drops.size() && world.snapshot(a).fallen.size()==2 &&
                    saves.read(run.id).completed==2,"Death repeated drops or revoked victory");
            require(world.missionStatus(a).hint.empty(),"A death after victory triggered a failure debriefing");
        }
        {
            // A new server must load the finished field, including changes
            // made after the objective completed, before adding the Basilica.
            Scene scene(options); if (argc<=3) fixture(scene);
            World world(scene,{true,"Campaign","",run.id,argv[2]});
            const auto owner=world.join("Leader","host","one",true);
            const auto savedSerial=saves.read(run.id).lastItemId;
            auto status=world.missionStatus(owner);
            require(status.completed==2 && status.members.front().dead,"Reopening revived a fallen operator");
            world.missionControl(owner,{MissionAction::ChooseOperator,status.revision,true,"fresh","Fresh"});
            world.missionControl(owner,{MissionAction::ChooseOperator,status.revision,true,"one","Leader"});
            require(world.missionStatus(owner).operatorId=="fresh","A dead operator could be selected again");
            world.missionControl(owner,{MissionAction::Start,status.revision});
            status=world.missionStatus(owner);
            if (!status.running) throw std::runtime_error("Restart with additive scenario: "+status.notice);
            require(saves.read(run.id).lastItemId==savedSerial+3,"Restart rewound campaign item IDs");
            auto& observer=const_cast<ServerPlayer&>(world.players().at(owner)).controller;
            const auto start=observer.feet();
            const auto bridge=campaignConfig().extraction;
            observer.teleport({bridge.x,start.y,bridge.y});
            const auto bodies=world.snapshot(owner).fallen;
            observer.teleport(start);
            require(std::any_of(bodies.begin(),bodies.end(),[&](const auto& body){
                return body.appearanceId>=firstBodyAppearance && body.appearance && *body.appearance==*encodedLook;
            }),"Reopening a campaign lost the fallen operator's appearance");
            const auto checkpoint=decodeCheckpoint(saves.read(run.id).checkpoint);
            const auto& carried=checkpoint.operators.at("guest:three").inventory.items;
            require(std::any_of(carried.begin(),carried.end(),[](const auto& entry){
                return entry.prototype=="advanced_bandage" && entry.quantity==6;
            }),"Yard supplies did not carry over to the Basilica");
            const auto garrison=campaignConfig().missions[2].firstActor;
            require(scene.groundItems->totalCount()==checkpoint.ground.size()+3 && scene.vehicles->count()==1 &&
                    scene.vehicles->pose(0).chassis.center==checkpoint.vehicles.front().chassis.center &&
                    !scene.zombies.instances.at(garrison).removed && !checkpoint.actors.empty() &&
                    !scene.zombies.instances.at(checkpoint.actors.front().id).removed,
                    "New scenario overwrote the inherited world or omitted the new encounter");
            world.missionControl(owner,{MissionAction::Retreat,status.revision});
            require(world.missionStatus(owner).onHold && !world.missionStatus(owner).savePending,
                    "Could not save an additive scenario");
        }
        {
            Scene scene(options); if (argc<=3) fixture(scene);
            World world(scene,{true,"Campaign","",run.id,argv[2]});
            const auto owner=world.join("Fresh","host","fresh",true);
            const auto held=world.missionStatus(owner);
            require(held.onHold && !held.paused,"Reopening a full retreat should offer Retry");
            world.missionControl(owner,{MissionAction::Ready,held.revision,true});
            world.missionControl(owner,{MissionAction::Start,held.revision});
            const auto checkpoint=decodeCheckpoint(saves.read(run.id).checkpoint);
            require(world.missionStatus(owner).running && scene.groundItems->totalCount()==checkpoint.ground.size() &&
                    !scene.zombies.instances.at(campaignConfig().missions[2].firstActor).removed,
                    "A reopened retry reissued gear or regenerated actors");
            // Disconnect partway through a jump so the exact saved position
            // differs even when the returning operator gets the same spawn slot.
            auto& controller=const_cast<ServerPlayer&>(world.players().at(owner)).controller;
            const auto jumping=controller.feet()+glm::vec3(0,.5f,0);
            controller.teleport(jumping);
            world.leave(owner);
            require(!decodeCheckpoint(saves.read(run.id).checkpoint).positions.empty(),
                "The last disconnect should pause the mission");
            const auto back=world.join("Fresh","host","fresh",true);
            const auto paused=world.missionStatus(back);
            require(paused.paused && paused.rejoining,"Last disconnect did not offer to resume");
            world.missionControl(back,{MissionAction::Ready,paused.revision,true});
            world.missionControl(back,{MissionAction::Start,paused.revision});
            require(world.missionStatus(back).running &&
                    glm::distance(world.players().at(back).controller.feet(),jumping)<.01f,
                "Resuming after a disconnect sent the operator back to the mission start");
            auto& survivor=const_cast<ServerPlayer&>(world.players().at(back));
            for (int i=0;i<45;++i) world.step();
            Command prone;
            prone.sequence=survivor.resolved+1;
            prone.movement.toggleProne=true;
            world.submit(back,Commands{{prone},0,{},world.snapshot(back).missionAttempt});
            for (int i=0;i<70;++i) world.step();
            require(survivor.controller.stance()==viewer::PlayerStance::Prone,"Operator did not go prone");
            // Obstructions can stop a prone transition partway. Compare the
            // actual head and hip positions, including that partial stance.
            const auto live=survivor.gait->pose();
            const auto skin=viewer::playerSkinMatrices(live);
            const auto head=glm::vec3(skin[viewer::playerRig::head]*glm::vec4(0,1.78f,0,1));
            survivor.vitals.applyDamage(1,viewer::InjuryBodyPart::UpperTorso);
            world.step();
            const auto fallen=decodeCheckpoint(saves.read(run.id).checkpoint).fallen;
            require(fallen.size()==checkpoint.fallen.size()+1,"Prone death did not leave one body");
            const auto rig=viewer::playerSkeleton(fallen.back().parts);
            require(glm::distance(rig.tips[2],head)<.01f,"Prone operator's head moved at death");
            const auto ragdollHips=glm::vec3((rig.bones[7][3]+rig.bones[9][3])*.5f);
            require(glm::distance(ragdollHips,live.pelvis)<.01f,"Prone operator's hips moved at death");
        }
        auto third=saves.create("Church"); saves.complete(third.id,0); saves.complete(third.id,1);
        {
            Scene scene(options); if (argc<=3) fixture(scene);
            World world(scene,{true,"Campaign","",third.id,argv[2]});
            const auto id=world.join("Driver","host","driver",true); auto revision=world.missionStatus(id).revision;
            world.missionControl(id,{MissionAction::Ready,revision,true});
            world.missionControl(id,{MissionAction::Start,revision,false});
            if (!world.missionStatus(id).running) throw std::runtime_error(world.missionStatus(id).notice);
            const auto patrolStart=campaignConfig().garrisonSolo;
            require(scene.zombies.scenarioDestination(patrolStart),"Missing road patrol route at deployment");
            for (int tick=0; tick<60; ++tick) world.step();
            const auto& actors=scene.zombies.instances;
            require(std::any_of(actors.begin()+patrolStart,actors.end(),[](const auto& actor) {
                return !actor.removed && actor.walking;
            }),"The road patrol stayed put while the team was at the checkpoint");
            passengerLoss(scene,world,id);
            const auto checkpoint=saves.read(third.id);
            require(checkpoint.completed==2,"Passenger death changed the saved checkpoint");
            retryBasilicaDrive(scene,world,id);
            auto& player=const_cast<ServerPlayer&>(world.players().at(id));
            const auto basilica=world.missionStatus(id);
            player.controller.teleport(basilica.extraction);
            world.step();
            require(scene.zombies.scenarioDestination(patrolStart),"Basilica retry lost the patrol route");
            require(world.missionStatus(id).running,"Church mission completed before its garrison was cleared");
            for (std::size_t actor=0;actor<scene.zombies.instances.size();++actor)
                if (!scene.zombies.instances[actor].removed) scene.zombies.knockDown(actor,{},viewer::SimulationClock::instance().seconds());
            world.step();
            world.missionControl(id,{MissionAction::AcceptVictory,world.missionStatus(id).revision});
            require(world.missionStatus(id).finished && saves.read(third.id).completed==3,"Church completion did not finish the campaign");
        }
        {
            Scene encounter(options); if (argc<=3) fixture(encounter);
            campaignEncounters(encounter,argv[2],argc>3);
        }
        Scene plain(options); if (argc<=3) fixture(plain); lobby(plain);
        roundtrip(MissionControl{MissionAction::Ready,4,true});
        roundtrip(MissionControl{MissionAction::SaveAndExit,4});
        MissionStatus paused;
        paused.paused=true;
        rejects([&] { encode(paused); });
        paused.onHold=paused.campaign=true;
        roundtrip(paused);
        paused.running=true;
        rejects([&] { encode(paused); });
        for (std::uint8_t retired : {3,4,5}) {
            rejects([&] { encode(MissionControl{static_cast<MissionAction>(retired),5,false}); });
            auto bytes=encode(MissionStatus{});
            // Invalid pause flag before the empty hint (u16) and location list (u32).
            bytes.at(bytes.size()-7)=retired;
            rejects([&] { decode(bytes.data(),bytes.size()); });
        }
        Snapshots playback;
        Snapshot first; first.tick=10; first.missionRevision=1; first.missionAttempt=1;
        require(playback.push(first,0),"Initial mission snapshot rejected");
        auto next=first; next.tick=11; next.missionRevision=2; next.missionAttempt=2;
        require(playback.push(next,.1),"New mission snapshot rejected");
        first.tick=12;
        require(!playback.push(first,.2),"A later packet published an obsolete mission revision");
        std::cout << "Campaign saves, mission placement/objectives and briefing lifecycle passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
