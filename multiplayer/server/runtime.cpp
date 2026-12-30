#include "compressed_map.hpp"
#include "runtime.hpp"
#include "application_paths.hpp"
#include "diagnostics/receiver.hpp"
#include "player_sessions.hpp"
#include "snapshot_schedule.hpp"
#include "ragdoll_pose_codec.hpp"
#include "network.hpp"
#include "world.hpp"
#include "window_save.hpp"
#include "character_appearances.hpp"
#include "voice_relay.hpp"
#include "session_settings.hpp"
#include "race_level.hpp"
#include "arena.hpp"
#include "campaign.hpp"
#include "zombie_models.hpp"
#include "zombie_navigation.hpp"
#include "zombie_scenario.hpp"
#include "dog_scenario.hpp"
#include <chrono>
#include <iostream>
#include <new>
#include <random>
#include <thread>

namespace multiplayer {
ServerExit runServer(ServerOptions serverOptions, const ServerSettings& settings,
               const std::function<bool()>& shouldStop,
               const std::function<void(std::uint16_t)>& ready,
               const std::function<void(double)>& simulationMilliseconds) {
    if (shouldStop()) return ServerExit::Stopped;
    auto& options = serverOptions.scene;
    if (options.campaignMode) {
        if (serverOptions.generatedScenario || !serverOptions.scenario.empty()) throw std::runtime_error("Choose campaign or a scenario");
        configureCampaign(options);
    }
    if (options.arenaMode) {
        if (serverOptions.generatedScenario || !serverOptions.scenario.empty())
            throw std::runtime_error("Choose arena or an installed scenario");
        configureArenaSession(options);
    }
    if (options.proceduralRace) {
        if (serverOptions.generatedScenario || !serverOptions.scenario.empty())
            throw std::runtime_error("Choose a procedural race or an installed scenario");
        configureProceduralRaceSession(options, *options.proceduralRace);
    }
    std::optional<viewer::ZombieScenarioConfig> selectedScenario = serverOptions.generatedScenario;
    if (!selectedScenario && !serverOptions.scenario.empty()) selectedScenario = viewer::loadZombieScenarioConfig(serverOptions.scenario);
    if (selectedScenario) {
        // An omitted seed rolls once per session, including retries with a new roster.
        if (selectedScenario->version >= viewer::namedZombieGroupsVersion && !selectedScenario->seed)
            selectedScenario->seed = std::random_device{}();
        if (selectedScenario->race) configureRaceSession(options, *selectedScenario->race);
    }
    auto navmesh = viewer::logicalMapPath(options.map);
    navmesh.replace_extension(".navmesh");
    multiplayer::ZombiePopulationLoader populationLoader;
    multiplayer::DogPopulationLoader dogPopulationLoader;
    std::optional<viewer::ZombieScenarioConfig::Player> scenarioPlayer;
    bool scaleAtDeployment = false;
    if (selectedScenario) {
        const auto& scenario = *selectedScenario;
        const auto capacity = scenario.count(settings.capacity);
        if (capacity > multiplayer::maxOutdoorZombies)
            throw std::runtime_error("Scenario exceeds the multiplayer zombie limit");
        options.zombieCount = capacity;
        if (scenario.race) options.dogCount = scenario.dogCount();
        if (!scenario.dogPacks.empty()) {
            options.dogCount = scenario.dogCount();
            dogPopulationLoader = [scenario](const auto& source, const auto& collision, const auto& model) {
                return viewer::loadDogScenario(source,collision,model,scenario);
            };
        }
        scenarioPlayer = scenario.player;
        if (!scenario.race && !options.spawn && scenario.player)
            options.spawn = glm::vec2(scenario.player->spawn[0], scenario.player->spawn[1]);
        scaleAtDeployment = capacity != scenario.count();
        if (scaleAtDeployment) {
            // The handshake fixes slot IDs before the team is known. Keep
            // unused outdoor slots ahead of the independent interior reserve.
            populationLoader = [capacity, navmesh, travel = scenario.needsNavigation()](
                    auto& models, const auto&, const auto& model, std::size_t dormant) {
                auto layer = models.place({}, false, capacity + dormant);
                layer.boundsMin = model.boundsMin;
                layer.boundsMax = model.boundsMax;
                if (travel) layer.enableNavigation(navmesh);
                return layer;
            };
        } else if (!scenario.hordes.empty())
            populationLoader = [scenario, navmesh](auto& models, const auto& collision, const auto& model, std::size_t dormant) {
                return viewer::loadZombieScenario(models, collision, model, navmesh, scenario, dormant);
            };
    }
    multiplayer::Scene scene(options, populationLoader, scenarioPlayer, SceneRole::Authority, dogPopulationLoader,
        selectedScenario ? selectedScenario->race : std::nullopt, settings.preload);
    const auto configuration = sessionSettings(options, scene);
    if (shouldStop()) return ServerExit::Stopped;
    viewer::WindowSave windowSave(scene.collision->windows(),serverOptions.windowSave,scene.mapSource);
    multiplayer::World world(scene,{true,serverOptions.briefingTitle,serverOptions.briefingDescription,
        serverOptions.campaignRun,serverOptions.campaignDirectory.empty()?campaignSaveDirectory():serverOptions.campaignDirectory,
        !serverOptions.windowSave.empty(),scaleAtDeployment ? std::move(selectedScenario) : std::nullopt});
    if (const auto* navigation = scene.zombies.navigation()) {
        std::cout << "Server zombie navigation: " << navmesh
                  << "; g+8h, 50000 nodes, " << navigation->pathArenaBytes() << " path bytes"
                  << "; cache SHA256 " << navigation->meshSha256()
                  << "; embedded replay SHA256 " << navigation->sourceSha256() << '\n';
    }
    multiplayer::Network network(options.fakeLagMs, options.fakeLossPercent);
    network.listen(settings.loopbackOnly ? 0 : options.port, settings.loopbackOnly, settings.capacity);
    if (shouldStop()) return ServerExit::Stopped;
    if (ready) ready(network.listeningPort());
    using Clock = std::chrono::steady_clock;
    std::optional<diagnostics::Receiver> reports;
    if (!settings.loopbackOnly && settings.ownerKey == ResumeToken{} && serverOptions.reportRetentionDays > 0) {
        reports.emplace(serverOptions.reportsDirectory.empty() ? userDataDirectory() / "received-reports" :
                        serverOptions.reportsDirectory, serverOptions.reportRetentionDays);
    }
    struct Peer {
        diagnostics::Inbox reports;
        std::uint32_t id = 0;
        std::size_t snapshotPhase = 0;
        std::optional<std::uint64_t> lastSnapshot;
        bool settingsRequested = false;
        VoiceRelay voice;
        std::string name;
        bool briefing = false;
        // MSVC cannot resolve the enclosing function's Clock alias here.
        std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
        std::optional<std::chrono::steady_clock::time_point> oversizedSince;
    };
    std::map<HSteamNetConnection, Peer> peers;
    PlayerSessions sessions;
    ServerCharacterAppearances appearances;
    RagdollPosePackets posePackets(scene.zombies.assets);
    // Building an update may already have changed this peer's setup queues or
    // receipts. A replacement socket starts with clean replication state.
    // Network::close defers removal to the event loop so broadcasts stay valid.
    const auto deliver = [&](HSteamNetConnection c, const auto& operation) {
        try {
            return operation();
        } catch (const OutgoingMessageTooLarge& error) {
            network.close(c, error.what(), outgoingSizeLimit);
        } catch (const std::bad_alloc&) {
            throw;
        } catch (const std::exception& error) {
            std::cerr << "Update failed for connection " << c << ": " << error.what() << '\n';
            network.close(c, "Server could not prepare your update", interruptedConnection);
        }
        return false;
    };
    const auto sendMessage = [&](HSteamNetConnection c, const Message& message, bool reliable) {
        return deliver(c, [&] { return network.send(c, message, reliable); });
    };
    const auto sendVoiceRoster = [&] {
        VoiceRoster roster;
        for (const auto& [connection, peer] : peers) {
            (void)connection;
            if (peer.id) roster.players.push_back({peer.id, peer.name});
        }
        for (const auto& [connection, peer] : peers)
            if (peer.id) sendMessage(connection, roster, true);
    };
    auto disconnect = [&](HSteamNetConnection c, const std::string& reason, int endReason = k_ESteamNetConnectionEnd_App_Generic) {
        const auto p = peers.find(c);
        if (p != peers.end()) {
            const auto id = p->second.id;
            if (id) {
                if (endReason != k_ESteamNetConnectionEnd_App_Generic)
                    std::cerr << "Connection lost player=" << id << " code=" << endReason
                              << network.failureStats(c) << '\n';
                appearances.leave(id);
                if (endReason == interruptedConnection) {
                    sessions.interrupt(id, Clock::now());
                    world.interruptConnection(id);
                } else {
                    sessions.leave(id);
                    world.leave(id);
                }
            }
            peers.erase(p);
            sendVoiceRoster();
            std::cout << "Disconnected: " << reason << std::endl;
        }
        network.close(c, reason, endReason);
    };
    const auto sendState = [&](HSteamNetConnection c, Peer& peer) {
        const auto id = peer.id;
        // Construction measures the base state before the final transport encode.
        // Either can exceed the limit. Keep the complete previous update in flight.
        try {
            const auto snapshot=world.snapshot(id);
            if (!network.send(c, snapshot, false)) return;
            appearances.trackBodies(id,snapshot.fallen);
            peer.lastSnapshot = world.tick();
        } catch (const OutgoingMessageTooLarge& error) {
            const auto now = Clock::now();
            if (!peer.oversizedSince) {
                peer.oversizedSince = now;
                std::cerr << "Skipping oversized world snapshot for player " << id << ": " << error.what() << '\n';
            } else if (now - *peer.oversizedSince >= std::chrono::seconds(2)) {
                network.close(c, std::string("World snapshot repeatedly too large: ") + error.what(), outgoingSizeLimit);
            }
            return;
        }
        peer.oversizedSince.reset();
        for (std::size_t i = 0; i < 4; ++i) {
            const auto dogs = world.nextDogs(id);
            if (!dogs || !network.send(c,*dogs,true)) break;
            world.dogsSent(id,*dogs);
        }
        for (std::size_t i = 0; i < 4; ++i) {
            const auto setups = world.nextSetups(id);
            if (!setups || !network.send(c, *setups, true)) break;
            world.setupsSent(id, *setups);
        }
        if (const auto frame=world.birdFrame(id); frame && network.send(c,*frame,true))
            world.birdFrameSent(id,frame->tick);
        for (std::size_t i = 0; i < multiplayer::Replication::maxPoseTransfers; ++i) {
            auto pose = world.nextPose(id);
            if (!pose) break;
            if (!network.sendPose(c, *pose, posePackets)) break;
            world.poseSent(id, *pose);
        }
    };
    const auto updatePlayer = [&](HSteamNetConnection c, Peer& peer) {
        return deliver(c, [&] { sendState(c, peer); return true; });
    };
    const auto start = Clock::now(); auto next = start;
    auto timingStart = start;
    double simulationSeconds = 0;
    std::size_t simulationTicks = 0;
    const auto step = SnapshotSchedule::slot;
    SnapshotSchedule snapshots(start);
    auto nextBriefing = start;
    std::cout << "Listening on UDP " << network.listeningPort() << " (maximum " << settings.capacity << " players)" << std::endl;
    while (!shouldStop() && (!options.seconds || std::chrono::duration<double>(Clock::now() - start).count() < options.seconds)) {
        const auto messages = network.receive();
        if (reports) {
            for (const auto& [connection, packet] : network.reportPackets) {
                auto peer = peers.find(connection);
                if (peer != peers.end() && peer->second.id)
                    reports->receive(peer->second.reports, connection, packet);
            }
            if (const auto ack = reports->poll()) network.sendReport(ack->connection, ack->id);
        }
        for (const auto id : sessions.expired(Clock::now())) {
            const auto peer = std::find_if(peers.begin(), peers.end(), [id](const auto& entry) { return entry.second.id == id; });
            if (peer != peers.end()) disconnect(peer->first, "Player reconnect window expired", resumeUnavailable);
            else {
                sessions.leave(id);
                world.leave(id);
            }
        }
        for (const auto& event : network.events) {
            // Network emits Connecting only after accepting the peer; Hello may already be queued.
            if (event.state == k_ESteamNetworkingConnectionState_Connecting) peers.try_emplace(event.connection);
            else if (event.state == k_ESteamNetworkingConnectionState_ClosedByPeer || event.state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally)
                disconnect(event.connection, event.reason, canReconnect(event.endReason) ? interruptedConnection :
                    event.endReason == malformedMessage ? malformedMessage : k_ESteamNetConnectionEnd_App_Generic);
        }
        for (const auto& [c, message] : messages) {
            const auto it = peers.find(c);
            if (it == peers.end()) continue;
            const bool joined = it->second.id != 0;
            try {
                if (std::holds_alternative<multiplayer::Goodbye>(message)) { disconnect(c, "Client left"); continue; }
                auto& peer = it->second;
                if (std::holds_alternative<RequestSessionSettings>(message)) {
                    if (peer.id || peer.settingsRequested) throw std::runtime_error("Duplicate session settings request");
                    // The hosting screen reloads the scene before presenting
                    // the host's token, even in a full lobby. Hello checks capacity.
                    peer.settingsRequested = true;
                    if (!sendMessage(c, configuration, true)) throw std::runtime_error("Cannot send session settings");
                } else if (const auto* hello = std::get_if<multiplayer::Hello>(&message)) {
                    if (peer.id || hello->fingerprint != scene.fingerprint) throw std::runtime_error("Content mismatch or duplicate hello");
                    auto token = hello->token;
                    if (hello->attempt) {
                        const auto binding = sessions.resume(*hello, c, Clock::now());
                        if (!binding) {
                            disconnect(c, "Player reconnect reservation is unavailable", resumeUnavailable);
                            continue;
                        }
                        if (binding->previous != k_HSteamNetConnection_Invalid) {
                            // The client can detect a one-way outage before the server does.
                            peers.erase(binding->previous);
                            network.close(binding->previous, "Connection replaced");
                            appearances.leave(binding->player);
                        }
                        peer.id = binding->player;
                        world.interruptConnection(peer.id);
                    } else {
                        if (world.players().size() >= settings.capacity) throw std::runtime_error("Server full");
                        peer.id = world.join(hello->characterName,hello->libraryId,hello->operatorId,
                            settings.ownerKey!=ResumeToken{} && hello->ownerKey==settings.ownerKey,
                            hello->briefing && !hello->libraryId.empty());
                        token = sessions.join(peer.id, c);
                    }
                    peer.briefing=hello->briefing;
                    // Scripted/headless clients retain their unattended startup path.
                    if (!peer.briefing && !hello->attempt) {
                        auto status=world.missionStatus(peer.id);
                        world.missionControl(peer.id,{MissionAction::Ready,status.revision,true});
                        status=world.missionStatus(peer.id);
                        world.missionControl(peer.id,{MissionAction::Start,status.revision,false});
                    }
                    peer.name = world.players().at(peer.id).characterName;
                    appearances.join(peer.id);
                    if (!sendMessage(c, multiplayer::Welcome{peer.id, token, reports.has_value()}, true)) {
                        disconnect(c, "Cannot send welcome", interruptedConnection);
                        continue;
                    }
                    sendVoiceRoster();
                    SnapshotSchedule::Loads loads{};
                    for (const auto& [other, recipient] : peers)
                        if (other != c && recipient.id) ++loads[recipient.snapshotPhase];
                    peer.snapshotPhase = SnapshotSchedule::leastLoaded(loads);
                    if (!updatePlayer(c, peer)) continue;
                    std::cout << (hello->attempt ? "Reconnected player " : "Joined player ") << peer.id << std::endl;
                } else if (const auto* commands = std::get_if<multiplayer::Commands>(&message); commands && peer.id) {
                    world.submit(peer.id, *commands);
                    sessions.confirm(peer.id);
                } else if (const auto* control=std::get_if<MissionControl>(&message); control && peer.id) {
                    const auto previous=world.players().at(peer.id).operatorRevision;
                    world.missionControl(peer.id,*control);
                    if (world.savedAndExiting()) break;
                    if (world.players().at(peer.id).operatorRevision!=previous) {
                        appearances.replace(peer.id);
                        peer.name=world.players().at(peer.id).characterName;
                        sendVoiceRoster();
                    }
                } else if (const auto* chunk = std::get_if<CharacterAppearanceChunk>(&message); chunk && peer.id) {
                    const auto revision=world.players().at(peer.id).operatorRevision;
                    if (chunk->operatorRevision>revision) throw std::runtime_error("Invalid operator revision");
                    if (chunk->operatorRevision==revision && appearances.receive(peer.id, *chunk)) {
                        world.setAppearance(peer.id,appearances.appearance(peer.id));
                        std::cout << "Character appearance accepted for player " << peer.id << std::endl;
                    }
                }
                else if (const auto* ack = std::get_if<multiplayer::PoseAck>(&message); ack && peer.id)
                    world.acknowledgePose(peer.id, *ack);
                else if (const auto* ack = std::get_if<multiplayer::ZombieSetupAck>(&message); ack && peer.id)
                    world.acknowledgeSetups(peer.id, *ack);
                else if (std::holds_alternative<multiplayer::BirdResync>(message) && peer.id)
                    world.requestBirdCheckpoint(peer.id);
                else if (const auto* voice = std::get_if<VoicePacket>(&message); voice && peer.id) {
                    const double now = std::chrono::duration<double>(Clock::now() - start).count();
                    if (const auto accepted = peer.voice.accept(peer.id, *voice, now))
                        for (const auto& [other, recipient] : peers)
                            if (other != c && recipient.id) sendMessage(other, *accepted, false);
                }
                else throw std::runtime_error("Unexpected client message");
                peer.last = Clock::now();
            } catch (const std::exception& error) {
                disconnect(c, error.what(), joined ? malformedMessage : k_ESteamNetConnectionEnd_App_Generic);
            }
        }
        if (world.savedAndExiting()) break;
        const auto now = Clock::now();
        if (now>=nextBriefing) {
            for (const auto& recipient : peers) {
                const auto& peer = recipient.second;
                if (peer.id && peer.briefing) deliver(recipient.first, [&] {
                    return network.send(recipient.first, world.missionStatus(peer.id), true);
                });
            }
            nextBriefing=now+std::chrono::milliseconds(150);
        }
        for (const auto& recipient : peers) {
            const auto c = recipient.first;
            const auto id = recipient.second.id;
            if (id) deliver(c, [&] {
                if (!appearances.pump(id, [&](const auto& chunk) { return network.send(c, chunk, true); }))
                    network.close(c, "Character appearance queue capacity exceeded", interruptedConnection);
                return true;
            });
        }
        for (auto it = peers.begin(); it != peers.end();) {
            const auto current = it++;
            // Discovery may transfer a generated height field before Goodbye.
            const auto timeout = current->second.id ? 10 : current->second.settingsRequested ? 30 : 5;
            if (std::chrono::duration<double>(now - current->second.last).count() > timeout)
                disconnect(current->first, "Client timeout", interruptedConnection);
        }
        int steps = 0;
        while (next <= now && steps++ < 8) {
            const auto tickStart = simulationMilliseconds ? Clock::now() : Clock::time_point{};
            const auto rate = world.simulationRate();
            world.step(); next += step / rate;
            if (simulationMilliseconds) {
                simulationSeconds += std::chrono::duration<double>(Clock::now() - tickStart).count();
                ++simulationTicks;
            }
        }
        windowSave.update(std::chrono::duration<double>(now-start).count());
        const auto due = snapshots.poll(now, world.simulationRate() > 1);
        for (auto& [c, peer] : peers)
            if (peer.id && due[peer.snapshotPhase] && peer.lastSnapshot != world.tick()) updatePlayer(c, peer);
        if (simulationMilliseconds && simulationTicks && now - timingStart >= std::chrono::seconds(1)) {
            simulationMilliseconds(simulationSeconds * 1000 / static_cast<double>(simulationTicks));
            simulationSeconds = 0;
            simulationTicks = 0;
            timingStart = now;
        }
        // Bound catch-up work under overload; gameplay dt remains fixed.
        if (next + std::chrono::milliseconds(500) < now) next = now;
        if (world.simulationRate() == 1) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        else if (next > Clock::now()) std::this_thread::sleep_until(next);
    }
    world.closeSession();
    windowSave.flush();
    if (world.savedAndExiting()) {
        for (const auto& peer:peers)
            network.close(peer.first,"Campaign saved. The host ended the session for everyone.",campaignSaved);
        return ServerExit::CampaignSaved;
    }
    std::cout << "SERVER ticks=" << world.tick() << " players=" << world.players().size() << '\n';
    return ServerExit::Stopped;
}

LocalServer::LocalServer(ServerOptions options, ServerSettings settings) {
    worker_ = std::thread([this, options = std::move(options), settings] {
        try {
            const auto outcome=runServer(options, settings, [this] { return stop_.load(); }, [this](std::uint16_t port) {
                std::lock_guard<std::mutex> lock(mutex_);
                state_.port = port;
            }, [this](double milliseconds) {
                std::lock_guard<std::mutex> lock(mutex_);
                state_.simulationMilliseconds = milliseconds;
            });
            std::lock_guard<std::mutex> lock(mutex_);
            state_.exit=outcome;
        } catch (const std::exception& error) {
            std::lock_guard<std::mutex> lock(mutex_);
            state_.error = error.what();
        }
        std::lock_guard<std::mutex> lock(mutex_);
        state_.finished = true;
    });
}
LocalServer::~LocalServer() {
    requestStop();
    if (worker_.joinable()) worker_.join();
}
void LocalServer::requestStop() { stop_.store(true); }
LocalServer::State LocalServer::state() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}
} // namespace multiplayer
