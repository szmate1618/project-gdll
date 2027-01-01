#include "client/options.hpp"
#include "client/session.hpp"
#include "server/runtime.hpp"
#include "server/world.hpp"
#include "network.hpp"
#include "session_settings.hpp"
#include "client/session_setup.hpp"
#include "campaign.hpp"
#include "session_peer.hpp"

void testReconnection(const multiplayer::ServerOptions& options, const std::string& fingerprint, bool expire);
#include <atomic>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>

namespace {
using namespace session_test;
void campaignSessions(const std::filesystem::path& map) {
    const auto directory=std::filesystem::temp_directory_path()/
        ("godollo-campaign-network-"+std::to_string(Clock::now().time_since_epoch().count()));
    multiplayer::CampaignSaves saves(directory);
    for (std::uint32_t mission=0;mission<multiplayer::campaignMissionCount;++mission) {
        const auto run=saves.create("Network campaign fixture");
        for (std::uint32_t completed=0;completed<mission;++completed) saves.complete(run.id,completed);
        multiplayer::ServerOptions options;
        options.scene.map=map; options.scene.port=0;
        options.scene.trees=options.scene.forests=false;
        multiplayer::configureCampaign(options.scene);
        options.campaignRun=run.id; options.campaignDirectory=directory;
        std::string fingerprint;
        { multiplayer::Scene scene(options.scene); fingerprint=scene.fingerprint; }
        multiplayer::ServerSettings settings{mission==0,mission==0?1u:multiplayer::maxPlayers};
        settings.ownerKey[0]=42;
        multiplayer::LocalServer server(options,settings);
        Peer player(ready(server),fingerprint,true);
        if (mission<=1) player.hello.ownerKey=settings.ownerKey;
        player.hello.libraryId="local";
        player.hello.operatorId="one";
        const auto poll=[&] {
            const auto state=server.state();
            require(!state.finished,"Campaign host stopped: "+state.error);
            player.poll();
            require(player.ended.empty(),"Campaign connection ended: "+player.ended);
        };
        waitFor([&] { poll(); return player.id && player.mission.revision && player.snapshotState; },"Campaign briefing did not connect");
        require(player.mission.owner==(mission<=1 ? player.id : 0u),"Host authority must follow the embedded server key");
        player.network.send(player.connection,multiplayer::MissionControl{multiplayer::MissionAction::ChooseOperator,
            player.mission.revision,true,"other","Hanna"},true);
        waitFor([&] { poll(); return player.mission.operatorRevision==1 && player.mission.operatorId=="other"; },
            "Changing operators was not acknowledged in briefing");
        require(!player.mission.members.front().ready,"Operator deployed before their appearance arrived");
        multiplayer::CharacterAppearance look;
        look.rgb.assign(multiplayer::characterTextureBytes,100);
        look.outfit=viewer::defaultCharacterOutfit();
        const auto encoded=multiplayer::encodeCharacterAppearance(look);
        player.network.send(player.connection,multiplayer::CharacterAppearanceChunk{0,
            std::uint32_t(encoded.size()),0,encoded,player.mission.operatorRevision},true);
        waitFor([&] { poll(); return player.mission.members.front().ready; },
            "The pending ready action did not complete after receiving the operator's look");
        const auto start=[&] {
            const auto revision=player.mission.revision;
            player.network.send(player.connection,multiplayer::MissionControl{multiplayer::MissionAction::Ready,revision,true},true);
            player.network.send(player.connection,multiplayer::MissionControl{multiplayer::MissionAction::Start,revision,false},true);
            waitFor([&] {
                poll();
                return !player.mission.briefing && player.snapshotState->missionRevision==player.mission.revision;
            },"Starting a campaign did not publish gameplay state");
            const auto& snapshot=*player.snapshotState;
            require(snapshot.missionAttempt && snapshot.mapMarks.size()==(mission==0?1u:2u),"Campaign targets were not transmitted");
            if (mission==0) {
                const auto& self=snapshot.players.at(0);
                require(self.slot==viewer::craftedSlot && self.equippedCrafted() &&
                        self.equippedCrafted()->prototype=="hunting_knife" && self.equippedCrafted()->id==self.equippedItem,
                        "First gameplay snapshot arrived without the drawn knife");
                for (const auto* item:{"reference_axe","spray_white"})
                    require(std::count_if(snapshot.groundItems.begin(),snapshot.groundItems.end(),[&](const auto& entry) {
                        return entry.prototype==item;
                    })==1,"Solo starting gear missing or duplicated in transit");
            }
            require(!player.mission.locations.empty() && player.mission.locations.front().radius==15 &&
                player.mission.locations.front().position==snapshot.mapMarks.front().position &&
                !player.mission.hint.empty(),"Checkpoint ring or active encounter hint missing in transit");
            for (const auto& mark:snapshot.mapMarks) require(mark.id && mark.player==0,"Campaign target ownership changed in transit");
            const auto received=player.snapshots;
            waitFor([&] { poll(); return player.snapshots>=received+3; },"Campaign host stopped after its first gameplay snapshot");
        };
        start();
        player.network.send(player.connection,multiplayer::MissionControl{multiplayer::MissionAction::Retreat,player.mission.revision,false},true);
        waitFor([&] { poll(); return player.mission.briefing; },"Campaign retreat did not return to briefing");
        require(player.mission.onHold && !player.mission.rejoining && !player.mission.paused,
            "The last retreat must offer a retry from the mission start");
        start();
        require(player.snapshotState->missionAttempt==2 && saves.read(run.id).completed==mission,
            "Campaign retry lost attempt/progress state");
        if (mission!=1) {
            server.requestStop();
            continue;
        }
        Peer guest(ready(server),fingerprint,true);
        waitFor([&] { poll(); guest.poll(); return guest.id && guest.mission.running; },"Guest did not reach briefing");
        const auto control=[](Peer& peer,multiplayer::MissionAction action) {
            peer.network.send(peer.connection,multiplayer::MissionControl{action,peer.mission.revision,true},true);
        };
        control(guest,multiplayer::MissionAction::SaveAndExit);
        control(guest,multiplayer::MissionAction::Ready);
        waitFor([&] { poll(); guest.poll(); return !guest.mission.briefing && guest.population==2; },
            "A guest could end the game or could not join the host");
        control(player,multiplayer::MissionAction::SaveAndExit);
        waitFor([&] {
            player.poll(); guest.poll();
            return server.state().finished && !player.ended.empty() && !guest.ended.empty();
        },"Host exit did not disconnect the entire party");
        require(server.state().exit==multiplayer::ServerExit::CampaignSaved &&
                player.endReason==multiplayer::campaignSaved && guest.endReason==multiplayer::campaignSaved &&
                !multiplayer::canReconnect(guest.endReason),"Clients should exit cleanly without reconnecting");
        const auto checkpoint=saves.read(run.id).checkpoint;
        const auto saved=multiplayer::decodeCheckpoint(checkpoint);
        require(saved.positions.size()==2 && saved.positions.count("local:other"),
            "Server did not save both deployed operators before closing");
        multiplayer::LocalServer reopened(options,settings);
        Peer returning(ready(reopened),fingerprint,true);
        returning.hello=player.hello;
        returning.hello.operatorId="other";
        waitFor([&] { returning.poll(); return returning.id && returning.mission.revision && returning.snapshotState; },
                "Could not reopen saved game");
        require(saved.elapsedTicks>0 && returning.snapshotState->worldTick()==saved.elapsedTicks,
                "The reopened server did not synchronize the campaign clock in briefing");
        require(returning.mission.paused && returning.mission.rejoining && returning.mission.onHold,
            "Reopened game did not offer to resume the same operator");
        // A host may also close an already paused lobby. Exercise the normal
        // guest client teardown, including its clean return to the main menu.
        auto client=options.scene;
        client.address="127.0.0.1:"+std::to_string(ready(reopened));
        client.headless=true;
        client.seconds=5;
        std::string notice;
        multiplayer::LocalSession local;
        local.endMessage=&notice;
        bool sent=false;
        const auto exitFromBriefing=[&] {
            returning.poll();
            if (!sent && returning.mission.members.size()==2) {
                control(returning,multiplayer::MissionAction::SaveAndExit);
                sent=true;
            }
        };
        require(multiplayer::runClientSession(client,nullptr,{},exitFromBriefing,{},nullptr,local)==0 &&
                notice.find("host ended the session")!=std::string::npos && saves.read(run.id).checkpoint==checkpoint,
            "Exiting a paused briefing lost the checkpoint or sent the guest into recovery");
    }
    std::filesystem::remove_all(directory);
    std::cout << "All campaign missions transmit targets and remain connected after starting and retrying\n";
}
void parser() {
    const auto parse = [](std::vector<std::string> values, const std::optional<viewer::Settings>& saved = {}) {
        std::vector<char*> pointers;
        for (auto& value : values) pointers.push_back(value.data());
        return multiplayer::parseGameOptions(static_cast<int>(pointers.size()), pointers.data(), saved);
    };
    using multiplayer::GameMode;
    const auto defaults = parse({"game"}).scene;
    require(defaults.graphics.distantScenery == viewer::distantSceneryShortcutIndex &&
            !defaults.graphics.sceneryAtlas, "New clients must start with the single image at 1 km");
    require(defaults.graphics.cosmeticDetail == viewer::CosmeticDetail::Cached, "New clients must start on Cached");
    require(defaults.graphics.predictiveScenery && defaults.graphics.gpuQueueLimit == 0,
            "New clients must enable prediction and leave queue scheduling to the driver");
    require(parse({"game"}).mode == GameMode::Menu, "Default must open menu");
    using viewer::WindowMode;
    using viewer::OpenGLVersion;
    require(defaults.graphics.windowMode == WindowMode::Maximized && !defaults.openGLOverride &&
            defaults.graphics.openGLVersion == OpenGLVersion::Auto,
            "Default startup must use a maximized window with automatic OpenGL selection");
    require(parse({"game", "--windowed"}).scene.graphics.windowMode == WindowMode::Windowed,
            "Windowed override must disable fullscreen");
    require(parse({"game", "--single-player"}).mode == GameMode::SinglePlayer, "Missing single-player flag");
    require(!parse({"game", "--single-player", "--no-cars"}).scene.cars, "Single-player lost --no-cars");
    const auto display = parse({"game", "--single-player", "--fullscreen", "--resolution", "960x540"});
    require(display.scene.graphics.windowMode == WindowMode::Fullscreen && display.scene.graphics.renderSize() == glm::ivec2(960, 540),
            "Display options were lost in the game-mode parser");
    require(defaults.graphics.renderSize() == glm::ivec2(1280, 720),
            "Default window rendering must use a separate fixed 720p target");
    require(parse({"game", "--fullscreen"}).scene.graphics.renderSize() == glm::ivec2(1280, 720),
            "Fullscreen must default to a separate 720p render target");
    viewer::Settings saved;
    saved.graphics.windowMode = WindowMode::Windowed;
    saved.graphics.openGLVersion = OpenGLVersion::GL43;
    saved.audio.volume = .27f;
    saved.graphics.resolution = 2; saved.graphics.distantScenery = 0; saved.graphics.shadowCasters = viewer::ShadowCasters::Trees;
    saved.graphics.sunShadowResolution = 2048;
    saved.graphics.skipHighestDetail = true; saved.graphics.sceneryAtlas = true;
    saved.graphics.ambientOcclusion = viewer::AmbientOcclusionQuality::Balanced;
    saved.graphics.cosmeticDetail = viewer::CosmeticDetail::Low;
    saved.graphics.vehicleLighting = false;
    saved.graphics.remoteHeadlightRange = 10;
    saved.graphics.predictiveScenery = false;
    saved.graphics.gpuQueueLimit = 3;
    const auto restored = parse({"game"}, saved).scene;
    require(restored.graphics.windowMode == WindowMode::Windowed && restored.graphics.openGLVersion == OpenGLVersion::GL43 &&
            restored.graphics.renderSize() == glm::ivec2(1920,1080) &&
            restored.graphics.distantScenery == 0 && restored.graphics.sceneryAtlas && restored.graphics.shadowCasters == viewer::ShadowCasters::Trees &&
            restored.graphics.sunShadowResolution == 2048 &&
            restored.graphics.skipHighestDetail && restored.graphics.ambientOcclusion == viewer::AmbientOcclusionQuality::Balanced &&
            restored.graphics.cosmeticDetail == viewer::CosmeticDetail::Low &&
            !restored.graphics.vehicleLighting && restored.graphics.remoteHeadlightRange == 10 &&
            !restored.graphics.predictiveScenery && restored.graphics.gpuQueueLimit == 3 &&
            restored.audioSettings.volume == .27f, "Saved preferences must initialize the game options");
    const auto overridden = parse({"game", "--fullscreen", "--resolution", "960x540", "--distant-scene-cache",
                                   "--predictive-scenery", "--gpu-queue-limit", "1", "--opengl-version", "3.3"}, saved).scene;
    require(overridden.graphics.windowMode == WindowMode::Fullscreen && overridden.openGLOverride == OpenGLVersion::GL33 &&
            overridden.graphics.openGLVersion == saved.graphics.openGLVersion &&
            overridden.graphics.renderSize() == glm::ivec2(960,540) &&
            viewer::distantSceneryDistances.at(overridden.graphics.distantScenery) == 1000 &&
            overridden.graphics.sunShadowResolution == 2048 &&
            overridden.graphics.skipHighestDetail && overridden.graphics.ambientOcclusion == viewer::AmbientOcclusionQuality::Balanced &&
            overridden.graphics.cosmeticDetail == viewer::CosmeticDetail::Low &&
            !overridden.graphics.vehicleLighting && overridden.graphics.remoteHeadlightRange == 10 &&
            overridden.graphics.predictiveScenery && overridden.graphics.gpuQueueLimit == 1 &&
            overridden.audioSettings.volume == .27f,
            "Explicit CLI options must override saved values while retaining other preferences");
    saved.graphics.windowMode = WindowMode::Fullscreen;
    require(parse({"game", "--windowed"}, saved).scene.graphics.windowMode == WindowMode::Windowed,
            "Explicit windowed option must override saved fullscreen");
    require(parse({"game", "--maximized"}, saved).scene.graphics.windowMode == WindowMode::Maximized &&
            parse({"game", "--opengl-version", "4.3"}).scene.openGLOverride == OpenGLVersion::GL43 &&
            parse({"game", "--opengl-version", "auto"}, saved).scene.openGLOverride == OpenGLVersion::Auto,
            "Explicit maximized and OpenGL choices must override startup preferences");
    for (const char* value : {"3", "4.2", "4.3x", "--host"}) {
        bool rejected = false;
        try { parse({"game", "--opengl-version", value}); } catch (const std::exception&) { rejected = true; }
        require(rejected, "Invalid OpenGL version accepted");
    }
    bool badResolution = false;
    try { parse({"game", "--resolution", "--host"}); } catch (const std::exception&) { badResolution = true; }
    require(badResolution, "A resolution value was interpreted as a game-mode flag");
    const auto manual = parse({"game", "--no-predictive-scenery", "--gpu-queue-limit", "2", "--host"});
    require(manual.mode == GameMode::Host && !manual.scene.graphics.predictiveScenery &&
            manual.scene.graphics.gpuQueueLimit == 2, "Queue selection must be independent of prediction and game mode");
    for (const auto* value : {"-1", "4", "1.5", "1x", "--host"}) {
        bool badQueue = false;
        try { parse({"game", "--gpu-queue-limit", value}); } catch (const std::exception&) { badQueue = true; }
        require(badQueue, "Invalid GPU queue limit accepted");
    }
    const auto host = parse({"game", "--host", "--port", "27022"});
    require(host.mode == GameMode::Host && host.scene.port == 27022, "Host port was lost");
    require(parse({"game", "--connect", "127.0.0.1:27022"}).mode == GameMode::Join, "Join flag changed");
    require(parse({"game", "--headless"}).mode == GameMode::Join, "Legacy headless client changed");
    bool rejected = false;
    try { parse({"game", "--single-player", "--host"}); } catch (const std::exception&) { rejected = true; }
    require(rejected, "Conflicting modes accepted");
}
void setupBeforeWelcome(const multiplayer::Options& options) {
    multiplayer::Scene scene(options);
    multiplayer::World world(scene);
    multiplayer::Network server;
    server.listen(0, true, 1);
    std::atomic<bool> stop{false}, acknowledgedBeforeWelcome{false};
    std::exception_ptr serverError;
    std::thread worker([&] {
        try {
            HSteamNetConnection peer = k_HSteamNetConnection_Invalid;
            std::optional<multiplayer::Snapshot> initial;
            auto nextSnapshot = Clock::now();
            while (!stop) {
                const auto messages = server.receive();
                for (const auto& [connection, message] : messages) {
                    if (std::holds_alternative<multiplayer::RequestSessionSettings>(message)) {
                        require(server.send(connection, multiplayer::sessionSettings(options, scene), true),
                                "Cannot send setup-order fixture settings");
                    } else if (const auto* hello = std::get_if<multiplayer::Hello>(&message)) {
                        require(hello->fingerprint == scene.fingerprint, "Setup-order fixture fingerprint differs");
                        peer = connection;
                        const auto id = world.join();
                        require(id == 1, "Setup-order fixture assigned unexpected player ID");
                        initial = world.snapshot(id);
                        // Lane 1 may outrun a delayed/retransmitted Welcome on
                        // lane 0. Force that order without timing or packet-loss
                        // assumptions by withholding Welcome until setup ack.
                        require(server.send(peer, multiplayer::ZombieSetups{}, true),
                            "Cannot send setup-order fixture metadata");
                    } else if (const auto* ack = std::get_if<multiplayer::ZombieSetupAck>(&message)) {
                        require(ack->zombies.empty() && !acknowledgedBeforeWelcome,
                            "Setup-order fixture received unexpected setup acknowledgement");
                        acknowledgedBeforeWelcome = true;
                        require(server.send(peer, multiplayer::Welcome{1}, true),
                            "Cannot send delayed fixture welcome");
                    } else if (std::holds_alternative<multiplayer::Goodbye>(message)) {
                        server.close(connection, "Client left");
                        peer = k_HSteamNetConnection_Invalid;
                    }
                }
                if (acknowledgedBeforeWelcome && peer != k_HSteamNetConnection_Invalid && Clock::now() >= nextSnapshot) {
                    require(initial && server.send(peer, *initial, false), "Cannot send setup-order fixture snapshot");
                    nextSnapshot = Clock::now() + std::chrono::milliseconds(20);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        } catch (...) { serverError = std::current_exception(); }
    });
    auto client = options;
    client.address = "127.0.0.1:" + std::to_string(server.listeningPort());
    client.headless = true; client.bot = true; client.seconds = .35;
    std::exception_ptr clientError;
    try { require(multiplayer::runClientSession(client) == 0, "Setup-order client session failed"); }
    catch (...) { clientError = std::current_exception(); }
    stop = true;
    worker.join();
    if (serverError) std::rethrow_exception(serverError);
    if (clientError) std::rethrow_exception(clientError);
    require(acknowledgedBeforeWelcome, "Client did not acknowledge setup before Welcome");
}
}
int main(int argc, char** argv) {
    try {
        require(argc == 2 || argc==3, "Expected synthetic map and optional campaign map");
        const bool expire = argc == 3 && std::string(argv[2]) == "--reconnect-expiry";
        if (argc == 3 && !expire && std::string(argv[2]) != "--reconnect") { campaignSessions(argv[2]); return 0; }
        parser();
        multiplayer::ServerOptions options;
        options.scene.map = argv[1]; options.scene.port = 0;
        options.scene.trees = options.scene.forests = false; options.scene.zombieCount = 0;
        std::string fingerprint;
        { multiplayer::Scene scene(options.scene); fingerprint = scene.fingerprint; }
        if (argc == 3) { testReconnection(options, fingerprint, expire); return 0; }
        for (int cycle = 0; cycle < 3; ++cycle) {
            multiplayer::LocalServer server(options, {true, 1});
            const auto port = ready(server);
            Peer local(port, fingerprint);
            waitFor([&] { local.poll(); return local.id && local.snapshots; }, "Private player failed to join");
            require(local.population == 1, "Single-player population is not one");
            if (cycle == 0) {
                waitFor([&] { local.poll(); return server.state().simulationMilliseconds.has_value(); },
                        "Local server did not publish simulation timing");
                const auto milliseconds = *server.state().simulationMilliseconds;
                require(std::isfinite(milliseconds) && milliseconds >= 0,
                        "Local server published invalid simulation timing");
            }
            {
                Peer other(port, fingerprint);
                waitFor([&] { local.poll(); other.poll(); return !other.ended.empty(); }, "Second local client was not rejected");
                require(other.ended.find("Server full") != std::string::npos && !other.id,
                        "Private session accepted another player");
            } // Destroying another endpoint must not kill the server/local client.
            const auto received = local.snapshots;
            waitFor([&] { local.poll(); return local.snapshots > received; }, "Endpoint destruction killed shared networking");
            server.requestStop();
            waitFor([&] { local.poll(); return !local.ended.empty(); }, "Host shutdown did not notify client");
            require(local.ended.find("Host ended") != std::string::npos, "Host shutdown reason was lost: " + local.ended);
        }
        {
            multiplayer::LocalServer server(options, {});
            const auto port = ready(server);
            std::vector<std::unique_ptr<Peer>> peers;
            for (std::size_t i = 0; i < multiplayer::maxPlayers; ++i) {
                peers.push_back(std::make_unique<Peer>(port, fingerprint));
                waitFor([&] { for (auto& peer : peers) peer->poll(); return peers.back()->id != 0; }, "Host join failed");
            }
            waitFor([&] {
                bool all = true;
                for (auto& peer : peers) { peer->poll(); all &= peer->population == 8; }
                return all;
            }, "Eight players did not share authoritative state");
            Peer ninth(port, fingerprint);
            waitFor([&] { for (auto& peer : peers) peer->poll(); ninth.poll(); return !ninth.ended.empty(); }, "Ninth player was not rejected");
            require(!ninth.id && ninth.ended.find("Server full") != std::string::npos, "Wrong full-server behavior");
            // A rejected handshake must release its transport slot for a retry.
            peers.back()->network.send(peers.back()->connection, multiplayer::Goodbye{}, true);
            waitFor([&] { for (auto& peer : peers) peer->poll(); return !peers.back()->ended.empty(); }, "Leaving peer was not removed");
            peers.pop_back();
            Peer mismatch(port, std::string(64, 'a'));
            waitFor([&] { mismatch.poll(); return !mismatch.ended.empty(); }, "Content mismatch was not rejected");
            require(!mismatch.id && mismatch.ended.find("Content mismatch") != std::string::npos, "Content validation changed");
            Peer retry(port, fingerprint);
            waitFor([&] { retry.poll(); return retry.id && retry.population == 8; }, "Released slot could not be reused");
            server.requestStop();
        }
        {
            multiplayer::LocalServer server(options,{true,1});
            Peer sleeper(ready(server),fingerprint);
            waitFor([&] { sleeper.poll(); return sleeper.id && sleeper.snapshots; }, "Sleep test player did not join");
            multiplayer::Command command; command.sequence=1;
            command.sleepAction=viewer::SleepAction{viewer::SleepActionKind::Suggest,sleeper.sleep.revision,30};
            require(sleeper.network.send(sleeper.connection,multiplayer::Commands{{command},0,{},sleeper.snapshotState->missionAttempt},true), "Sleep request send failed");
            waitFor([&] { sleeper.poll(); return sleeper.sleep.sleeping; }, "Authority never started sleep");
            const auto sleepStart=Clock::now();
            waitFor([&] { sleeper.poll(); return !sleeper.sleep.sleeping; }, "Accelerated sleep never completed");
            const double elapsed=std::chrono::duration<double>(Clock::now()-sleepStart).count();
            require(sleeper.sleep.wakeReason==viewer::SleepWakeReason::Rested && elapsed<4 &&
                sleeper.sleep.endsAt-sleeper.sleep.startedAt==25,
                "Half an hour of game time did not complete under accelerated fixed steps");
            const auto awakeTick=sleeper.tick;
            const auto awakeStart=Clock::now();
            waitFor([&] { sleeper.poll(); return Clock::now()-awakeStart>std::chrono::milliseconds(250); }, "Wake pacing wait failed");
            require(sleeper.tick-awakeTick<60 && !sleeper.sleep.sleeping,
                "Server remained accelerated after waking");
            server.requestStop();
        }
        {
            multiplayer::LocalServer server(options,{false,8});
            const auto port=ready(server);
            Peer leader(port,fingerprint,true), guest(port,fingerprint,true);
            const auto poll=[&] { leader.poll(); guest.poll(); };
            waitFor([&] { poll(); return leader.id && guest.id && leader.mission.members.size()==2 && guest.mission.members.size()==2; },"Briefing roster did not reach connected clients");
            // Connection acceptance order is intentionally unspecified.
            Peer& host=leader.mission.coordinator==leader.id?leader:guest;
            Peer& friendPeer=&host==&leader?guest:leader;
            require(host.mission.briefing && friendPeer.mission.briefing,"Network join bypassed briefing");
            const auto revision=host.mission.revision;
            host.network.send(host.connection,multiplayer::MissionControl{multiplayer::MissionAction::Ready,revision,true},true);
            friendPeer.network.send(friendPeer.connection,multiplayer::MissionControl{multiplayer::MissionAction::Ready,revision,true},true);
            waitFor([&] { poll(); return std::all_of(host.mission.members.begin(),host.mission.members.end(),[](const auto& member) { return member.ready; }); },"Readiness was not replicated");
            host.network.send(host.connection,multiplayer::MissionControl{multiplayer::MissionAction::Start,revision,false},true);
            waitFor([&] { poll(); return !host.mission.briefing && !friendPeer.mission.briefing; },"Ready network team could not start");
            friendPeer.network.send(friendPeer.connection,multiplayer::MissionControl{multiplayer::MissionAction::Abandon,friendPeer.mission.revision,false},true);
            waitFor([&] { poll(); return host.mission.briefing && friendPeer.mission.briefing; },"Network abandon did not return the team to briefing");
            require(host.id && friendPeer.id && host.ended.empty() && friendPeer.ended.empty(),"Abandon disconnected the team");
            server.requestStop();
        }
        // Exercise the actual client session repeatedly in this same process.
        for (bool single : {true, false, true}) {
            auto configuredHost = options;
            configuredHost.scene.dayNight = {3.25, 0};
            configuredHost.scene.spawn = glm::vec2(116, -71);
            configuredHost.scene.cars = false;
            multiplayer::LocalServer server(configuredHost, {single, single ? 1u : multiplayer::maxPlayers});
            multiplayer::Options client;
            client.map = options.scene.map;
            client.address = "127.0.0.1:" + std::to_string(ready(server));
            client.headless = true; client.bot = true; client.seconds = .25;
            require(multiplayer::runClientSession(client) == 0, "Client did not discover host world settings");
        }
        setupBeforeWelcome(options.scene);
        {
            auto invalid = options; invalid.scene.map = "missing-session-map.glb";
            multiplayer::LocalServer server(invalid, {});
            waitFor([&] { return server.state().finished; }, "Failed startup did not finish");
            require(!server.state().error.empty() && !server.state().port, "Startup error was not published");
        }
        {
            auto first = std::make_unique<multiplayer::LocalServer>(options, multiplayer::ServerSettings{});
            auto conflict = options; conflict.scene.port = ready(*first);
            multiplayer::LocalServer second(conflict, {});
            waitFor([&] { const auto state = second.state(); return state.port || state.finished; }, "Second server startup did not finish");
            require(!second.state().error.empty() && !second.state().port, "Port conflict reported readiness");
            {
                Peer original(conflict.scene.port, fingerprint);
                waitFor([&] { original.poll(); return original.id && original.snapshots; }, "Failed bind disrupted the original host");
            }
            first->requestStop();
            waitFor([&] { return first->state().finished; }, "Original host did not stop");
            first.reset();
            multiplayer::LocalServer replacement(conflict, {});
            require(ready(replacement) == conflict.scene.port, "Stopped host did not release its port");
        }
        {
            multiplayer::LocalServer cancelled(options, {});
            cancelled.requestStop();
            waitFor([&] { return cancelled.state().finished; }, "Cancelled startup did not finish");
        }
        std::cout << "Private admission, eight-player hosting, shutdown, retries and repeated client sessions passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
