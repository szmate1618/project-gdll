#include "procedural_race_session.hpp"
#include "server/runtime.hpp"
#include "server/world.hpp"
#include "session_settings.hpp"
#include "client/session_setup.hpp"
#include "network.hpp"
#ifdef TEST_PROCEDURAL_MINIMAP
#include "minimap.hpp"
#include "minimap_roads.hpp"
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
#include <vector>

namespace {
using namespace multiplayer;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F run, const char* message) {
    try { run(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
ProceduralRaceDescriptor descriptor() {
    ProceduralRaceDescriptor result;
    result.vehicle = viewer::loadVehicleConfigs(resourceRoot()/"vehicles").front().id;
    return result;
}
Options options(const std::filesystem::path& missingMap, const ProceduralRaceDescriptor& descriptor) {
    Options result; result.map=missingMap; result.trees=result.forests=true;
    configureProceduralRaceSession(result,descriptor);
    return result;
}
void wireChecks(const ProceduralRaceDescriptor& descriptor) {
    SessionSettings settings; settings.raceMode=true; settings.proceduralRace=descriptor;
    settings.proceduralRaceData=generateSessionRace(descriptor).data;
    settings.trees=settings.forests=false;
    const auto bytes=encode(settings); const auto copy=std::get<SessionSettings>(decode(bytes.data(),bytes.size()));
    require(copy.proceduralRace && copy.proceduralRace->version==viewer::proceduralRaceVersion &&
        copy.proceduralRace->seed==descriptor.seed && copy.proceduralRace->vehicle==descriptor.vehicle &&
        copy.proceduralRace->laps==descriptor.laps && copy.proceduralRace->players==descriptor.players &&
        copy.proceduralRaceData && copy.proceduralRaceData->heights==settings.proceduralRaceData->heights &&
        encode(copy)==bytes && bytes.size()<maxMessageBytes,
        "Canonical procedural terrain and descriptor did not survive the wire budget");
    std::cout<<"Generated race settings transfer: "<<bytes.size()<<" bytes\n";
    settings.proceduralRace->version=0; rejects([&]{encode(settings);},"Unsupported terrain algorithm version was accepted");
    settings.proceduralRace=descriptor; settings.proceduralRace->players=9;
    rejects([&]{encode(settings);},"Oversized procedural starting grid was accepted");
    settings.proceduralRace=descriptor; settings.sessionLevel="outside.glb";
    rejects([&]{encode(settings);},"Procedural descriptor accepted an installed map at the same time");
    settings.sessionLevel.clear(); settings.proceduralRace->vehicle="../outside";
    rejects([&]{encode(settings);},"Invalid procedural vehicle ID was accepted");
}
void sceneChecks(const std::filesystem::path& missingMap, const ProceduralRaceDescriptor& descriptor) {
    auto authorityOptions=options(missingMap,descriptor);
    Scene authority(authorityOptions);
    require(authority.mapSource.path().empty() && authority.race && authority.race->starts.size()==descriptor.players &&
        !authority.model.primitives.empty() && !authority.trees && !authority.forests,
        "Procedural scene did not adopt the generated world and grid");
    require(!std::filesystem::exists(missingMap),"Procedural scene unexpectedly wrote a map file");
    const auto settings=sessionSettings(authorityOptions,authority);
    require(settings.proceduralRaceData && authority.proceduralRaceData &&
        settings.proceduralRaceData->heights==authority.proceduralRaceData->heights,
        "Authority did not publish its canonical height field");
    Options local; local.map=missingMap.parent_path()/"other-client-missing.glb";
    const auto configured=applySessionSettings(local,settings);
    require(configured.raceCheckpoints.size()==authority.race->checkpoints.size(),
        "Generated race checkpoint markers were lost during discovery");
    for (std::size_t i=0;i<configured.raceCheckpoints.size();++i)
        require(glm::length(configured.raceCheckpoints[i]-(authority.race->checkpoints[i].a+authority.race->checkpoints[i].b)*.5f)<.001f,
            "Generated race map marker is not centered on its gate");
    Scene replica(configured,{},std::nullopt,SceneRole::Replica);
    const auto* limits=authority.collision->mapLimits();
    const auto* remote=replica.collision->mapLimits();
    require(limits && remote && limits->minimum==remote->minimum && limits->maximum==remote->maximum &&
            limits->contains(authority.spawnEye) && !limits->contains(authority.model.boundsMax+glm::vec3(1,0,1)),
            "Generated race must have matching map walls on the authority and replica");
    require(authority.fingerprint==replica.fingerprint && authority.model.boundsMin==replica.model.boundsMin &&
        authority.model.boundsMax==replica.model.boundsMax,"Clients reconstructed a different terrain world");
    require(replica.vehicles->count()==0 && replica.mapSource.path().empty(),"Replica tried to load a procedural map file or author cars");
    const auto normal=applySessionSettings(configured,SessionSettings{});
    require(!normal.proceduralRace && !normal.proceduralRaceData && !normal.raceMode && normal.raceCheckpoints.empty(),
        "Ordinary session retained a previous procedural descriptor or terrain");
    auto missingTerrain=configured; missingTerrain.proceduralRaceData.reset();
    rejects([&]{Scene invalid(missingTerrain,{},std::nullopt,SceneRole::Replica);},
        "Replica silently generated terrain when host samples were missing");
    auto invalidSettings=settings; invalidSettings.proceduralRaceData.reset();
    rejects([&]{applySessionSettings(local,invalidSettings);},"Missing host terrain was accepted during discovery");
    invalidSettings=settings; invalidSettings.proceduralRace.reset();
    rejects([&]{applySessionSettings(local,invalidSettings);},"Orphan host terrain was accepted during discovery");
    auto altered=configured; ++altered.proceduralRaceData->heights.front();
    Scene alteredReplica(altered,{},std::nullopt,SceneRole::Replica);
    require(alteredReplica.fingerprint!=authority.fingerprint &&
        alteredReplica.model.primitives.front().vertices.front().position.y!=
            authority.model.primitives.front().vertices.front().position.y,
        "Replica ignored host height samples or omitted them from its geometry fingerprint");
    configureProceduralRaceSession(altered,descriptor);
    require(!altered.proceduralRaceData,"Choosing a new generated race retained downloaded terrain");
    rejects([&]{sceneFingerprint(authorityOptions,0,authority.spawnEye,{});},"Procedural scene skipped actual geometry hashing");
    const auto geometryA=sceneFingerprint(authorityOptions,0,authority.spawnEye,{},std::string(64,'a'));
    const auto geometryB=sceneFingerprint(authorityOptions,0,authority.spawnEye,{},std::string(64,'b'));
    require(geometryA!=geometryB,"Actual generated geometry is missing from the handshake identity");
    auto changed=authorityOptions; ++changed.proceduralRace->seed;
    require(sceneFingerprint(changed,0,authority.spawnEye,{},std::string(64,'a'))!=geometryA,
        "Procedural algorithm descriptor is missing from the handshake identity");
#ifdef TEST_PROCEDURAL_MINIMAP
    require(viewer::findMinimapSource(authority.model).has_value(),"Generated terrain cannot supply its minimap");
    require(!viewer::prepareMinimapRoads(authority.model).vertices.empty(),"Generated track is missing from the minimap");
#endif
    World world(authority); const auto player=world.join(); const auto snapshot=world.snapshot(player);
    require(authority.vehicles->count()==descriptor.players && snapshot.players.front().vehicle==0 &&
        snapshot.players.front().seat==0 && snapshot.players.front().race,
        "Generated terrain did not spawn a racer in its selected car");
    for (int i=0;i<12;++i) world.step();
    require(world.snapshot(player).players.front().vehicle==0,"Procedural grid lost its driver during physics stepping");
}
void supportedStartingGrids(const std::filesystem::path& missingMap) {
    for (const auto* carId:{"toyota_corolla_1999","mercedes_benz_s_500_1995"}) {
        auto selected=descriptor(); selected.vehicle=carId; selected.seed=42;
        const auto car=viewer::loadVehicleConfig(resourceRoot()/"vehicles"/(selected.vehicle+".toml"));
        Scene scene(options(missingMap,selected));
        std::vector<float> highest;
        for (const auto& start:scene.race->starts) {
            const float low=scene.model.boundsMin.y-2,high=scene.model.boundsMax.y+2;
            const auto center=scene.collision->groundAt(start.position.x,start.position.y,low,high);
            require(center.has_value(),"Raw terrain starting grid lost its center support");
            float maximum=center->height;
            const auto rotation=glm::angleAxis(glm::radians(-90.f-start.yawDegrees),glm::vec3(0,1,0));
            for (float x:{-car.dimensions.x*.5f,0.f,car.dimensions.x*.5f})
                for (float z:{-car.dimensions.z*.5f,0.f,car.dimensions.z*.5f}) {
                    const auto point=glm::vec3(start.position.x,0,start.position.y)+rotation*glm::vec3(x,0,z);
                    const auto hit=scene.collision->groundAt(point.x,point.z,low,high);
                    require(hit.has_value() && hit->normal.y>=.8f,"Raw starting footprint has no supported ground");
                    maximum=std::max(maximum,hit->height);
                }
            highest.push_back(maximum);
        }
        World world(scene); std::vector<std::uint32_t> players;
        for (std::size_t i=0;i<highest.size();++i) players.push_back(world.join());
        const auto initial=world.snapshot(players.front());
        require(initial.players.size()==highest.size(),"Raw starting grid did not seat every driver");
        for (std::size_t i=0;i<highest.size();++i) {
            const auto pose=scene.vehicles->pose(i).chassis;
            require(std::isfinite(pose.center.x) && std::isfinite(pose.center.y) && std::isfinite(pose.center.z) &&
                pose.center.y>=highest[i]+viewer::vehiclePivotHeight-.001f,
                "Starting car was not placed above its complete raw terrain footprint");
            require(initial.players[i].vehicle==i && initial.players[i].seat==0,
                "Raw starting grid did not assign distinct driver seats");
        }
        (void)encode(initial);
        for (int tick=0;tick<24;++tick) world.step();
        const auto settled=world.snapshot(players.front());
        (void)encode(settled);
        for (std::size_t i=0;i<highest.size();++i)
            require(settled.players[i].vehicle==i && settled.players[i].seat==0,
                "Suspension settling lost a raw terrain grid driver");
    }
}
void liveChecks(const std::filesystem::path& missingMap, const ProceduralRaceDescriptor& descriptor) {
    ServerOptions selected; selected.scene=options(missingMap,descriptor);
    LocalServer server(selected,{true,2});
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
    while (!server.state().port && !server.state().finished && std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    require(server.state().error.empty() && server.state().port,"Procedural terrain server did not initialize without a map file");
    Options local; local.map=missingMap.parent_path()/"uninstalled-client-map.glb";
    local.address="127.0.0.1:"+std::to_string(server.state().port);
    const auto configured=discoverSession(local,{},{});
    require(configured && configured->proceduralRace && configured->proceduralRaceData && configured->sessionLevel.empty(),
        "Client did not download canonical terrain before scene loading");
    Scene replica(*configured,{},std::nullopt,SceneRole::Replica);
    Network network; const auto connection=network.connect(local.address); bool seated=false;
    while (!seated && std::chrono::steady_clock::now()<deadline) {
        const auto messages=network.receive();
        for (const auto& event:network.events)
            if (event.state==k_ESteamNetworkingConnectionState_Connected) network.send(connection,Hello{replica.fingerprint},true);
        for (const auto& [sender,message]:messages) {
            (void)sender;
            if (const auto* snapshot=std::get_if<Snapshot>(&message)) seated=snapshot->tick>=3 && !snapshot->players.empty() &&
                snapshot->players.front().vehicle==0 && snapshot->players.front().seat==0 && snapshot->players.front().race.has_value();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    require(seated,"Procedural terrain fingerprint handshake did not publish the seated racer");
    const auto late=discoverSession(local,{},{});
    require(late && late->proceduralRaceData &&
        late->proceduralRaceData->heights==configured->proceduralRaceData->heights,
        "Late join did not receive the authority's original terrain samples");
    Scene lateReplica(*late,{},std::nullopt,SceneRole::Replica);
    require(lateReplica.fingerprint==replica.fingerprint,"Late join reconstructed a different canonical world");
    bool secondDriver=false;
    const auto observeLateJoin=[&] {
        require(server.state().error.empty(),"Procedural race server failed during late join");
        for (const auto& [sender,message]:network.receive()) {
            (void)sender;
            if (const auto* snapshot=std::get_if<Snapshot>(&message))
                for (const auto& player:snapshot->players)
                    secondDriver=secondDriver || (player.vehicle==1 && player.seat==0 && player.race.has_value());
        }
    };
    local.headless=local.bot=true; local.seconds=.4;
    require(runClientSession(local,nullptr,{},observeLateJoin)==0 && secondDriver,
        "Real client session did not download terrain and join a distinct seated race slot");
    server.requestStop();
}
}
int main(int argc,char** argv) {
    try {
        if (argc!=2) throw std::runtime_error("Procedural race scratch directory missing");
        const auto missing=std::filesystem::absolute(argv[1])/"no-installed-level.glb";
        require(!std::filesystem::exists(missing),"Procedural runtime fixture unexpectedly contains a map");
        const auto selected=descriptor(); wireChecks(selected); sceneChecks(missing,selected); supportedStartingGrids(missing); liveChecks(missing,selected);
        std::cout<<"Procedural terrain generation, descriptor validation, geometry handshake, minimap and live seated spawn passed\n";
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
