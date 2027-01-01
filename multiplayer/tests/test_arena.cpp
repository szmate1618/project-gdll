#include "arena.hpp"
#include "arena_level.hpp"
#include "server/world.hpp"
#include "session_settings.hpp"
#include "client/arena_record.hpp"
#include "client/snapshots.hpp"
#include "simulation_clock.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace multiplayer;
void require(bool okay,const char* message) { if (!okay) throw std::runtime_error(message); }
template<class F> void rejects(F action) { bool failed=false; try { action(); } catch (const std::exception&) { failed=true; } require(failed,"Invalid arena data was accepted"); }
void geometryChecks(const viewer::Model& model, const viewer::CollisionWorld& collision) {
    for (float side : {-1.f,1.f}) {
        for (int step=0;step<=20;++step) {
            const float x=side*(12+float(step)*.5f);
            const auto ground=collision.groundAt(x,0,-1,5);
            require(ground && std::abs(ground->height-float(step)*.175f)<.025f,"Central ramp has a gap or wrong height");
        }
        require(collision.groundAt(side*23,0,3,4).has_value(),"Upper walkway has no ground");
        for (int row=0;row<10;++row) {
            const auto ground=collision.groundAt(side*(12.1f+float(row)),2,-1,4);
            require(ground && std::abs(ground->height-.35f*float(row+1))<.01f,"Stand row has the wrong elevation");
        }
    }
    require(!collision.contacts({0,.01f,24},.3f,1.8f).empty(),"End wall is not solid");
    require(!collision.contacts({24.5f,6,3},.3f,1.8f).empty(),"Side window is not closed");
    require(collision.contacts({0,.01f,20},.3f,1.8f).empty(),"Goal opening is blocked");
    require(!collision.contacts({1.54f,.01f,20},.1f,1.8f).empty(),"Goal post is not solid");
    for (const auto& mesh : model.primitives) for (std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]], b=mesh.vertices[mesh.indices[i+1]], c=mesh.vertices[mesh.indices[i+2]];
        require(glm::dot(glm::cross(b.position-a.position,c.position-a.position),a.normal)>0,"Stadium triangle has invalid winding");
    }
}
void recordChecks(const std::filesystem::path& directory) {
    const auto profile=directory/"record-player.json";
    std::filesystem::remove(directory/"arena-records/record-player.json");
    ArenaRecord first(profile); require(first.best()==0,"New player has an existing record");
    first.reached(3); first.reached(2);
    ArenaRecord reload(profile); require(reload.best()==3,"Arena best was not persisted monotonically");
    reload.reached(4); require(ArenaRecord(profile).best()==4,"Arena record replacement failed");
    reload.reached(9);
    first.reached(5);
    require(first.best()==9 && ArenaRecord(profile).best()==9,"An older session lowered the character's best wave");
    const auto temporary = directory/"arena-records/record-player.json.tmp";
    std::filesystem::create_directory(temporary);
    rejects([&]{first.reached(10);});
    require(first.best()==9 && ArenaRecord(profile).best()==9, "Failed write advanced the arena record");
    std::filesystem::remove(temporary);
    first.reached(10);
    require(ArenaRecord(profile).best()==10, "Could not retry the same wave after a failed write");
    require(ArenaRecord(directory/"other-player.json").best()==0,"Arena records leaked between players");
    rejects([&]{reload.reached(100001);});
    const auto corrupt = directory/"arena-records/corrupt.json";
    for (const auto* wave : {"-1", "1.5", "100001", "4294967297", "\"3\""}) {
        std::ofstream(corrupt) << R"({"schema":"godollo.arena-record","version":1,"highest_wave":)" << wave << "}";
        rejects([&]{ArenaRecord invalid(directory/"corrupt.json");});
    }
    std::ofstream(corrupt) << "{}";
    rejects([&]{ArenaRecord invalid(directory/"corrupt.json");});
}
}
int main(int argc,char** argv) {
    try {
        require(argc==2,"Expected isolated fixture directory");
        const auto directory=std::filesystem::path(argv[1]); std::filesystem::create_directories(directory);
        recordChecks(directory);
        Options options; options.map=directory/"nonexistent.glb"; configureArenaSession(options);
        options.zombieAssets=TEST_ZOMBIE_MODEL;
        Scene authority(options); geometryChecks(authority.model,*authority.collision);
        require(authority.initialInventory.items().size()==1 && authority.initialInventory.items().begin()->second.prototype()=="reference_axe" &&
            authority.initialInventory.hotbar()[0]==authority.initialInventory.items().begin()->first && authority.initialWeapons.slot()==viewer::craftedSlot &&
            authority.initialWeapons.craftedItem()->id()==authority.initialInventory.items().begin()->first &&
            std::abs(authority.initialWeapons.craftedItem()->inventory().model.massKg-2.8f)<.001f,
            "Arena loadout does not equip the gripped 2.8 kg reference axe");
        for (std::size_t slot=0;slot<viewer::equipmentSlotCount;++slot)
            require(authority.initialWeapons.state(slot).owned==(slot==viewer::craftedSlot),"Arena granted equipment other than the reference axe");
        auto settings=sessionSettings(options,authority);
        auto bytes=encode(settings); settings=std::get<SessionSettings>(decode(bytes.data(),bytes.size()));
        Options local; local.map=directory/"also-missing.glb";
        local.zombieAssets=options.zombieAssets;
        Scene replica(applySessionSettings(local,settings),{},std::nullopt,SceneRole::Replica);
        require(replica.fingerprint==authority.fingerprint,"Arena host and replica fingerprints differ");
        auto invalid=settings; invalid.raceMode=true; rejects([&]{encode(invalid);});
        invalid=settings; invalid.cars=true; rejects([&]{applySessionSettings(local,invalid);});
        auto altered=authority.model; altered.primitives[0].vertices[0].position.x+=.1f;
        require(viewer::arenaLevelFingerprint(altered)!=viewer::arenaLevelFingerprint(authority.model),"Arena fingerprint ignores changed geometry");
        Command alt; alt.sequence=1; alt.objectHandling=true; alt.interactionDirection=glm::vec3(0,0,-1); alt.gripScroll=1;
        for (const bool canAct : {true,false}) {
            auto constrained=alt;
            constrainArenaCommand(constrained,canAct);
            const auto encoded=encode(Commands{{constrained}});
            const auto decoded=std::get<Commands>(decode(encoded.data(),encoded.size())).commands.front();
            require(!decoded.objectHandling && !decoded.interactionDirection && decoded.gripScroll==0 &&
                decoded.slot==viewer::craftedSlot,"Arena must remove freehand rays when disabling Alt handling");
        }
        World world(authority); const auto first=world.join();
        require(authority.zombies.behaviors.entries().empty(),"Arena started before a participant joined");
        world.step();
        auto state=world.snapshot(first);
        require(state.players[0].arena && state.players[0].arena->wave==1 && state.players[0].arena->remaining==1,"Arena did not start with one zombie");
        require(std::abs(world.players().at(first).controller.feet().z+10)<.1f &&
            std::abs(authority.zombies.instances[0].restRoot[3].z-10)<.1f,"First wave did not start in opposite half centres");
        const auto second=world.join();
        require(world.snapshot(second).players.back().arena->wave==1,"Late join restarted the arena");
        require(authority.vehicles->count()==0 && authority.groundItems->count()==0,"Arena contains starting world equipment");
        for (std::uint32_t wave=1;wave<=3;++wave) {
            const auto now=viewer::SimulationClock::instance().seconds();
            const auto firstActor = wave * (wave - 1) / 2;
            for (std::size_t id=0;id<wave;++id) require(authority.zombies.knockDown(firstActor + id,{},now),"Failed to kill a wave actor");
            std::vector<std::size_t> corpseHandles;
            for (std::size_t id=0;id<firstActor+wave;++id)
                corpseHandles.push_back(authority.zombies.instances[id].ragdollHandle);
            // Both participants move to the other half before the final kill resolves.
            for (const auto player : {first,second}) {
                auto& mutablePlayer=const_cast<ServerPlayer&>(world.players().at(player));
                require(mutablePlayer.controller.spawn({float(player),1.7f,wave%2?10.f:-10.f},*authority.collision),"Could not move test participant");
            }
            world.step(); state=world.snapshot(first);
            require(state.players[0].arena->wave==wave+1 && state.players[0].arena->remaining==wave+1,"Cleared wave did not advance exactly once");
            const auto nextFirst = wave * (wave + 1) / 2;
            for (std::size_t id=0;id<nextFirst;++id)
                require(authority.zombies.instances[id].ragdoll && !authority.zombies.instances[id].removed &&
                        authority.zombies.instances[id].physicsRagdoll && authority.zombies.instances[id].ragdollHandle == corpseHandles[id],
                        "Starting a new wave must preserve all previous corpses and their physical rigs");
            for (std::size_t id=nextFirst;id<=nextFirst+wave;++id) {
                const auto& zombie=authority.zombies.instances[id];
                require(!zombie.removed && !zombie.ragdoll && zombie.restRoot[3].z*(wave%2?-1.f:1.f)>7,"Wave spawned in the occupied half or reused a corpse");
                require(!authority.zombies.wounds().find(id) && !authority.zombies.damage().injury(id),"Fresh wave actor retained injuries");
            }
        }
        bytes=encode(state); auto copied=std::get<Snapshot>(decode(bytes.data(),bytes.size()));
        require(copied.players[0].arena->wave==4,"Arena wave did not survive the wire");
        Commands input; Command command; command.sequence=1; command.slot=0; command.left=true;
        input.commands.push_back(command); world.submit(first,input);
        for (int i=0;i<5;++i) world.step();
        require(world.players().at(first).weapons.slot()==viewer::craftedSlot && !world.players().at(first).weapons.state(0).owned,"Arena accepted a firearm slot request");
        world.leave(second);
        // Exercise the actual Reference Axe against a real arena rig, in addition
        // to the controlled knockdowns used to check wave placement above.
        authority.zombies.setPerceptionEnabled(false);
        constexpr std::size_t fourthWaveFirst = 6;
        for (std::size_t id=fourthWaveFirst;id<fourthWaveFirst+4;++id) authority.zombies.setInteriorSleeping(id,true);
        authority.zombies.respawnZombie(fourthWaveFirst,glm::translate(glm::mat4(1),{0,.01f,-1.25f}));
        auto& fighter=const_cast<ServerPlayer&>(world.players().at(first));
        fighter.controller.teleport({0,.002f,0});
        fighter.camera.setPosition(fighter.controller.eyePosition()); fighter.camera.setOrientation(-90,0);
        bool axeHit=false;
        for (std::uint64_t sequence=2;sequence<240 && !axeHit;++sequence) {
            Command cut; cut.sequence=sequence; cut.slot=static_cast<std::uint8_t>(viewer::craftedSlot);
            cut.movement.yawDegrees=-90; cut.left=true;
            if (sequence%60==2) cut.drag={-40,0};
            world.submit(first,Commands{{cut}}); world.step();
            axeHit=authority.zombies.damage().injury(fourthWaveFirst) || world.snapshot(first).players.front().arena->wave>4;
        }
        require(axeHit,"Equipped reference axe did not damage a nearby arena zombie");
        const_cast<ServerPlayer&>(world.players().at(first)).vitals.applyDamage(1000, viewer::InjuryBodyPart::UpperTorso);
        world.step(); const auto ended=world.snapshot(first).players.front().arena;
        require(ended->finished && ended->wave>=4,"All players down did not end the run");
        std::cout << "Arena geometry, discovery, waves, co-op, loadout, records and death checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
