#include "race_level.hpp"
#include "race_progress.hpp"
#include "server/world.hpp"
#include "server/runtime.hpp"
#include "session_settings.hpp"
#include "client/session_setup.hpp"
#include "network.hpp"
#include <json.hpp>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <thread>

namespace {
using namespace multiplayer;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F run, const char* message) {
    try { run(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
void integer(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<std::uint8_t>(value >> shift));
}
void ground(const std::filesystem::path& file) {
    using Json = nlohmann::json;
    std::vector<std::uint8_t> binary;
    for (const auto p : {glm::vec3(-100,0,-100), {-100,0,100}, {100,0,100}, {100,0,-100}})
        for (int axis = 0; axis < 3; ++axis) { std::uint32_t bits; std::memcpy(&bits, &p[axis], 4); integer(binary,bits); }
    for (std::uint8_t index : {0,1,2,0,2,3}) binary.push_back(index);
    while (binary.size() % 4) binary.push_back(0);
    Json document = {
        {"asset", {{"version","2.0"}}}, {"scene",0}, {"scenes",Json::array({{{"nodes",{0}}}})},
        {"nodes",Json::array({{{"mesh",0},{"name","terrain"}}})},
        {"meshes",Json::array({{{"primitives",Json::array({{{"attributes",{{"POSITION",0}}},{"indices",1}}})}}})},
        {"buffers",Json::array({{{"byteLength",binary.size()}}})},
        {"bufferViews",Json::array({{{"buffer",0},{"byteOffset",0},{"byteLength",48}},{{"buffer",0},{"byteOffset",48},{"byteLength",6}}})},
        {"accessors",Json::array({{{"bufferView",0},{"componentType",5126},{"count",4},{"type","VEC3"}},
                                  {{"bufferView",1},{"componentType",5121},{"count",6},{"type","SCALAR"}}})}
    };
    auto json = document.dump(); while (json.size()%4) json += ' ';
    std::vector<std::uint8_t> bytes;
    integer(bytes,0x46546c67); integer(bytes,2); integer(bytes,static_cast<std::uint32_t>(28+json.size()+binary.size()));
    integer(bytes,static_cast<std::uint32_t>(json.size())); integer(bytes,0x4e4f534a);
    bytes.insert(bytes.end(),json.begin(),json.end());
    integer(bytes,static_cast<std::uint32_t>(binary.size())); integer(bytes,0x004e4942);
    bytes.insert(bytes.end(),binary.begin(),binary.end());
    std::filesystem::create_directories(file.parent_path());
    std::ofstream output(file,std::ios::binary);
    output.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    require(bool(output),"Cannot write race ground fixture");
}
viewer::RaceScenarioConfig raceConfig() {
    viewer::RaceScenarioConfig race;
    race.level = "levels/flat/ground.glb";
    race.vehicle = viewer::loadVehicleConfigs(resourceRoot()/"vehicles").front().id;
    race.laps = 2;
    race.startFinish = {{-15,30},{15,30}};
    race.checkpoints = {{{-15,10},{15,10}},{{-15,20},{15,20}}};
    race.starts = {{{-5,-5},90},{{5,-5},0}};
    return race;
}
void progressChecks(const viewer::RaceScenarioConfig& race) {
    RaceProgressTracker skipped(race,{0,15},0);
    skipped.update({0,35},1);
    require(skipped.state().completedLaps==0 && skipped.state().nextCheckpoint==0,"Skipped checkpoint awarded a lap");
    RaceProgressTracker backwards(race,{0,35},0);
    backwards.update({0,0},1);
    require(backwards.state().nextCheckpoint==0,"Backward gate crossing advanced the race");
    RaceProgressTracker fast(race,{0,0},0);
    fast.update({0,35},1);
    require(fast.state().completedLaps==1 && !fast.state().finished,"Swept crossings lost ordered gates");
    fast.update({0,0},2); fast.update({0,35},3);
    require(fast.state().finished && fast.state().seconds==3,"Race did not finish after the required laps");
    fast.update({0,0},4); require(fast.state().seconds==3,"Finished timer kept advancing");
    RaceProgressTracker outside(race,{20,0},0); outside.update({20,35},1);
    require(outside.state().nextCheckpoint==0,"Crossing outside a gate's endpoints advanced progress");
    RaceProgressTracker unattended(race,{0,0},0); unattended.update({0,35},1,false); unattended.update({0,36},2);
    require(unattended.state().completedLaps==0,"Unattended car movement awarded checkpoint progress");
    auto reordered=race; reordered.startFinish={{-15,5},{15,5}};
    RaceProgressTracker order(reordered,{0,0},0); order.update({0,35},1);
    require(order.state().completedLaps==0 && order.state().nextCheckpoint==2,"Finish before checkpoints awarded a lap on the same sweep");
}
Options sceneOptions(const std::filesystem::path& root, const viewer::RaceScenarioConfig& race) {
    Options options; options.map=root/"output/default.glb"; options.trees=options.forests=false;
    options.zombieCount=options.dogCount=0;
    configureRaceSession(options,race);
    configureRaceSession(options,race); // Setup and runtime each enforce the selected level.
    return options;
}
void settingsChecks(const std::filesystem::path& root, const viewer::RaceScenarioConfig& race) {
    auto options=sceneOptions(root,race); Scene authority(options,{},std::nullopt,SceneRole::Authority,{},race);
    auto settings=sessionSettings(options,authority);
    const auto bytes=encode(settings); settings=std::get<SessionSettings>(decode(bytes.data(),bytes.size()));
    Options local; local.map=root/"output/default.glb"; local.trees=local.forests=false;
    const auto configured=applySessionSettings(local,settings);
    require(configured.raceCheckpoints.size()==race.checkpoints.size(),"Race checkpoint markers were lost during discovery");
    for (std::size_t i=0; i<race.checkpoints.size(); ++i)
        require(glm::length(configured.raceCheckpoints[i]-(race.checkpoints[i].a+race.checkpoints[i].b)*.5f)<.001f,
            "Race marker is not at the checkpoint center");
    auto invalid=settings; invalid.raceCheckpoints.resize(1025);
    rejects([&]{encode(invalid);},"Network accepted too many race checkpoint markers");
    invalid=settings; invalid.raceMode=false;
    rejects([&]{encode(invalid);},"Network accepted checkpoint markers outside race mode");
    invalid=settings; invalid.raceCheckpoints.front().x=1e8f;
    rejects([&]{encode(invalid);},"Network accepted an out-of-bounds checkpoint marker");
    Scene replica(configured,{},std::nullopt,SceneRole::Replica);
    require(replica.mapSource.path()==options.map && replica.fingerprint==authority.fingerprint,"Negotiated race level did not preserve the content fingerprint");
    require(replica.vehicles->count()==0 && authority.vehiclePlacements->empty(),"Race scene loaded ordinary parked cars");
    settings.sessionLevel="../outside.glb"; rejects([&]{encode(settings);},"Network accepted a parent-relative level path");
    settings.sessionLevel="/tmp/outside.glb"; rejects([&]{encode(settings);},"Network accepted an absolute level path");
}
void gridChecks(const std::filesystem::path& root, const viewer::RaceScenarioConfig& race) {
    auto options=sceneOptions(root,race); Scene scene(options,{},std::nullopt,SceneRole::Authority,{},race); World world(scene);
    require(scene.vehicles->count()==2,"Race did not create one car per authored grid slot");
    const auto first=world.join(), second=world.join();
    auto snapshot=world.snapshot(first);
    require(!snapshot.vehicles.at(0).radioOn && !snapshot.vehicles.at(1).radioOn,
            "Race cars should start with their radios off");
    scene.vehicles->toggleRadio(0);
    require(scene.vehicles->radioOn(0) && !scene.vehicles->radioOn(1), "The two race cars shared a switch");
    require(snapshot.players[0].vehicle==0 && snapshot.players[1].vehicle==1 &&
        snapshot.players[0].seat==0 && snapshot.players[1].seat==0,"Race players did not spawn in distinct driver seats");
    require(std::abs(world.players().at(first).camera.yawDegrees()-90)<.001f &&
        std::abs(world.players().at(second).camera.yawDegrees())<.001f,"Authored race headings changed convention");
    rejects([&]{world.join();},"Race grid accepted more drivers than starting slots");
    const auto bytes=encode(snapshot); const auto copy=std::get<Snapshot>(decode(bytes.data(),bytes.size()));
    require(copy.players[0].race && copy.players[0].race->totalLaps==2,"Race progress did not survive the wire");
    auto pose=scene.vehicles->pose(0); const auto offset=glm::vec4(0,0,40,0);
    pose.chassis.center+=glm::vec3(offset); for (auto& wheel:pose.wheels) wheel[3]+=offset;
    scene.vehicles->setPose(0,pose,{});
    world.step(); require(world.snapshot(first).players[0].race->completedLaps==1,"Authority did not advance ordered race gates");
    scene.vehicles->drive(0,-1,0,false);
    scene.vehicles->beforeStep(tickSeconds);
    require(scene.vehicles->powertrain(0).pendingGear<0,"Race driver did not start shifting into reverse");
    world.leave(first); const auto replacement=world.join();
    const auto reused=world.snapshot(replacement).players.back();
    require(!scene.vehicles->radioOn(0), "Reset grid slot retained the previous driver's switch");
    require(scene.vehicles->powertrain(0).pendingGear==1 && scene.vehicles->simulating(0) && scene.vehicles->simulating(1),
        "Replacement driver inherited a gear change or disabled another car");
    require(replacement>second && reused.vehicle==0 && reused.race->completedLaps==0 &&
        std::abs(scene.vehicles->pose(0).chassis.center.z+5)<.001f,"Disconnect did not reuse and reset its grid slot");
}
void gridValidationChecks(const std::filesystem::path& root, const viewer::RaceScenarioConfig& race) {
    const auto options=sceneOptions(root,race);
    for (const auto offset : {glm::vec2(0),glm::vec2(.5f,.5f)}) {
        auto overlapping=race; overlapping.starts[1].position=overlapping.starts[0].position+offset;
        Scene invalid(options,{},std::nullopt,SceneRole::Authority,{},overlapping);
        rejects([&]{World world(invalid);},"Intersecting authored grid cars were accepted");
        require(invalid.vehicles->count()==0,"Invalid race grid created a partial fleet");
    }
    Scene scene(options,{},std::nullopt,SceneRole::Authority,{},race);
    RaceSession session(scene); VehicleSeats seats(scene); viewer::FPSController visitor, racer;
    viewer::Camera visitorCamera,racerCamera;
    seats.assign(99,0,1,visitor,visitorCamera);
    auto moved=scene.vehicles->pose(0); moved.chassis.center.z=7; scene.vehicles->setPose(0,moved,{});
    session.join(1,seats,racer,racerCamera,0);
    require(seats.car(1)==1 && scene.vehicles->pose(0).chassis.center.z==7,
        "Reusing a free race slot moved another player's occupied car");
    rejects([&]{session.join(2,seats,racer,racerCamera,0);},"Race grid reused a passenger's occupied car");
}
void liveChecks(const std::filesystem::path& root, const viewer::RaceScenarioConfig& race) {
    ServerOptions serverOptions; serverOptions.scene.map=root/"output/default.glb";
    serverOptions.scene.trees=serverOptions.scene.forests=false;
    viewer::ZombieScenarioConfig scenario; scenario.race=race; serverOptions.generatedScenario=scenario;
    LocalServer server(serverOptions,{true,1});
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(12);
    while (!server.state().port && !server.state().finished && std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    require(server.state().error.empty() && server.state().port,"Generated race runtime did not start");
    Options local; local.map=root/"output/default.glb"; local.address="127.0.0.1:"+std::to_string(server.state().port);
    const auto configured=discoverSession(local,{},{});
    require(configured && configured->raceMode && configured->map.filename()=="ground.glb","Race level was not discovered before map loading");
    Scene replica(*configured,{},std::nullopt,SceneRole::Replica);
    Network network; const auto connection=network.connect(local.address); bool seated=false;
    while (!seated && std::chrono::steady_clock::now()<deadline) {
        const auto messages=network.receive();
        for (const auto& event:network.events)
            if (event.state==k_ESteamNetworkingConnectionState_Connected) network.send(connection,Hello{replica.fingerprint},true);
        for (const auto& [sender,message]:messages) {
            (void)sender;
            if (const auto* snapshot=std::get_if<Snapshot>(&message)) seated=snapshot->tick>=10 && !snapshot->players.empty() &&
                snapshot->players.front().vehicle==0 && snapshot->players.front().seat==0 && snapshot->players.front().race.has_value();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    require(seated,"Live race handshake did not publish its seated racer");
    server.requestStop();
}
}
int main(int argc,char** argv) {
    try {
        if (argc!=2) throw std::runtime_error("Race fixture directory missing");
        const std::filesystem::path root=std::filesystem::absolute(argv[1]); const auto race=raceConfig();
        ground(root/race.level); progressChecks(race); settingsChecks(root,race); gridValidationChecks(root,race); gridChecks(root,race); liveChecks(root,race);
        std::cout<<"Race levels, directional gates, grid ownership, progress, reconnects and live handshake passed\n";
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
