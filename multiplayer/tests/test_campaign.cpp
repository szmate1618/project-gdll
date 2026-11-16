#include "campaign.hpp"
#include "server/world.hpp"
#include "session_settings.hpp"
#include "simulation_clock.hpp"
#include "model_merge.hpp"
#include "building_footprints.hpp"
#include "inventory_state.hpp"
#include "client/snapshots.hpp"
#include "../../tests/house_fixture.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace multiplayer;
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F action) {
    bool failed=false; try { action(); } catch (const std::exception&) { failed=true; }
    require(failed,"Invalid campaign input accepted");
}
void fixture(Scene& scene) {
    scene.floorplans.reset(); scene.collision.reset(); scene.doors.reset();
    viewer::Model model; model.materials.resize(1);
    interior_fixture::quad(model,{-500,0,-2000},{-500,0,2000},{500,0,2000},{500,0,-2000},"terrain");
    for (int i=0;i<9;++i) {
        const auto name="building_campaign_"+std::to_string(i);
        auto house=house_fixture::house(glm::translate(glm::mat4(1),{float(i%3)*60-200,0,float(i/3)*60-300}),false);
        for (auto& draw:house.draws) if (draw.name.rfind("building_house",0)==0) draw.name.replace(0,14,name);
        house.buildingUses[name]={i==8?"basilica":"house",{},{}};
        viewer::appendStaticModel(model,std::move(house));
    }
    interior_fixture::bounds(model); scene.model=std::move(model);
    scene.doors=std::make_unique<viewer::DoorLayer>(viewer::prepareDoorPanels(scene.model),scene.physics);
    scene.collision=std::make_unique<viewer::CollisionWorld>(scene.model,std::vector<viewer::TrunkCollider>{},scene.doors.get());
    scene.floorplans=std::make_unique<viewer::FloorplanLayer>(scene.model,*scene.doors,*scene.collision);
    scene.spawnEye={0,1.7f,0};
}
void roundtrip(const Message& message) {
    const auto bytes=encode(message); require(encode(decode(bytes.data(),bytes.size()))==bytes,"Mission wire roundtrip changed");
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
    Commands stale; stale.commands.push_back(Command{}); stale.commands.back().sequence=1; stale.missionAttempt=1;
    world.submit(b,stale);
    require(world.players().at(b).pending.empty(),"Delayed gameplay input crossed a mission retry");
}
}
int main(int argc,char** argv) {
    try {
        require(argc>=3,"Expected map and isolated save directory");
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
        options.trees=options.forests=argc>3; options.birds=false; options.dogCount=0; options.zombieCount=256;
        Scene scene(options);
        if (argc<=3) fixture(scene);
        {
            World world(scene,{true,"Campaign","",run.id,argv[2]});
            const auto a=world.join("Leader"),b=world.join("Friend");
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
            require(scene.groundItems->count()==2,"Mission one must place one knife per player");
            std::size_t living=0;
            for (const auto& actor:scene.zombies.instances) if (!actor.removed) ++living;
            require(living==40,"Mission one must place 20 zombies per player");
            for (const auto& [id,player]:world.players()) {
                (void)id;
                require(player.inventory.items().empty() && player.weapons.slot()==viewer::punchSlot,"Mission one inventory is not empty");
            }
            const auto houseA=scene.floorplans->footprints().find(world.players().at(a).controller.feet());
            const auto houseB=scene.floorplans->footprints().find(world.players().at(b).controller.feet());
            require(houseA && houseB && houseA!=houseB,"Players did not spawn in separate houses");
            world.missionControl(a,{MissionAction::Abandon,world.missionStatus(a).revision,false});
            require(saves.read(run.id).completed==0,"Abandon advanced campaign progress");
            start();
            auto& players=const_cast<std::map<std::uint32_t,ServerPlayer>&>(world.players());
            const auto extract=world.missionStatus(a).extraction;
            players.at(a).controller.teleport(extract); world.step();
            require(world.missionStatus(a).running,"Mission completed with only one survivor extracted");
            players.at(b).controller.teleport(extract+glm::vec3(1,0,0)); world.step();
            require(!world.missionStatus(a).running && saves.read(run.id).completed==1,"Extraction did not persist campaign progress");
            start();
            require(scene.vehicles->count()==1 && scene.vehicles->config(0).id=="japanese_kei_truck_1990s","Supply mission did not create kei truck");
            require(scene.groundItems->count()==16,"Supply mission has wrong cache contents");
            viewer::GroundItems replica(scene.physics,true);
            applyGround(replica,scene.initialInventory,captureGround(*scene.groundItems,world.missionStatus(a).target));
            require(replica.count()==16,"An empty-inventory replica could not receive campaign supplies");
            world.step(); require(world.missionStatus(a).running,"Supply mission completed before collection");
            world.missionControl(a,{MissionAction::Abandon,world.missionStatus(a).revision,false});
            start(); require(scene.vehicles->count()==1 && scene.groundItems->count()==16,"Retry duplicated supply equipment");
            for (const auto& pose:scene.groundItems->poses()) {
                auto& collector=players.at(a);
                collector.inventory=scene.initialInventory; collector.weapons=scene.initialWeapons;
                collector.controller.teleport(pose.body.center-glm::vec3(0,.3f,0));
                const auto acquire=[&] {
                    for (const auto& [reference,container]:collector.inventory.layout())
                        for (int y=0;y<container.grid.height;++y) for (int x=0;x<container.grid.width;++x)
                            if (scene.groundItems->take(pose.entry.id,collector.inventory,collector.weapons,{reference,x,y,0},pose.body.center)) return true;
                    return false;
                };
                require(acquire(),"Campaign supply could not be acquired through the inventory transaction API");
                world.step();
            }
            auto truck=scene.vehicles->pose(0);
            const auto displacement=extract+glm::vec3(0,1,0)-truck.chassis.center;
            truck.chassis.center+=displacement;
            for (auto& wheel:truck.wheels) wheel[3]+=glm::vec4(displacement,0);
            scene.vehicles->setPose(0,truck,{});
            players.at(a).controller.teleport(extract); players.at(b).controller.teleport(extract+glm::vec3(1,0,0));
            world.step();
            require(!world.missionStatus(a).running && saves.read(run.id).completed==2,"Gathering supplies and returning the team/truck did not complete mission two");
        }
        auto third=saves.create("Church"); saves.complete(third.id,0); saves.complete(third.id,1);
        {
            World world(scene,{true,"Campaign","",third.id,argv[2]});
            const auto id=world.join(); auto revision=world.missionStatus(id).revision;
            world.missionControl(id,{MissionAction::Ready,revision,true});
            world.missionControl(id,{MissionAction::Start,revision,false});
            require(world.missionStatus(id).running,"Church mission did not deploy");
            auto& player=const_cast<ServerPlayer&>(world.players().at(id));
            player.controller.teleport(world.missionStatus(id).extraction); world.step();
            require(world.missionStatus(id).running,"Church mission completed before its garrison was cleared");
            for (std::size_t actor=0;actor<scene.zombies.instances.size();++actor)
                if (!scene.zombies.instances[actor].removed) scene.zombies.knockDown(actor,{},viewer::SimulationClock::instance().seconds());
            world.step();
            require(world.missionStatus(id).finished && saves.read(third.id).completed==3,"Church completion did not finish the campaign");
        }
        Scene plain(options); if (argc<=3) fixture(plain); lobby(plain);
        roundtrip(MissionControl{MissionAction::Ready,4,true});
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
