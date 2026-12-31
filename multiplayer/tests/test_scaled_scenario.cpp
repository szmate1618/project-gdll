#include "client/session_setup.hpp"
#include "session_peer.hpp"

#include <algorithm>
#include <iostream>

namespace {
using namespace multiplayer;
using namespace session_test;

void control(Peer& peer, MissionAction action) {
    require(peer.network.send(peer.connection, MissionControl{action, peer.mission.revision, true}, true),
            "Could not send briefing command");
}

void scaledScenario(const std::filesystem::path& map, const std::filesystem::path& scenario,
                    const std::filesystem::path& character) {
    ServerOptions options;
    options.scene.map = map;
    options.scene.zombieAssets = character;
    options.scene.port = 0;
    options.scene.cars = options.scene.trees = options.scene.forests = options.scene.zombiePerception = false;
    options.scenario = scenario;
    LocalServer server(options, {true, maxPlayers});
    const auto port = ready(server);
    auto local = options.scene;
    local.address = "127.0.0.1:" + std::to_string(port);
    const auto discovered = discoverSession(local, {}, {});
    require(discovered && discovered->replicaZombieCount == 6, "Expected two guard slots and four patrol slots");
    const Scene replica(*discovered, {}, {}, SceneRole::Replica);
    require(!replica.zombies.navigation(), "Replica loaded scenario navigation");
    Peer host(port, replica.fingerprint, true);
    std::optional<Peer> guest;
    const auto poll = [&] {
        host.poll();
        if (guest) guest->poll();
        const auto state = server.state();
        require(!state.finished, "Scenario host stopped: " + state.error);
        require(host.ended.empty(), "Host disconnected: " + host.ended);
    };
    waitFor([&] { poll(); return host.id && host.mission.revision && host.snapshotState; }, "Missing solo briefing");
    require(host.snapshotState->zombies.empty(), "Undeployed slots appeared in the briefing");

    const auto start = [&](unsigned attempt, std::size_t count) {
        control(host, MissionAction::Ready);
        if (guest) control(*guest, MissionAction::Ready);
        waitFor([&] {
            poll();
            return std::all_of(host.mission.members.begin(), host.mission.members.end(),
                               [](const auto& member) { return member.ready; });
        }, "The team did not ready up");
        control(host, MissionAction::Start);
        waitFor([&] {
            poll();
            const auto& snapshot = *host.snapshotState;
            return host.mission.running && snapshot.missionAttempt == attempt && snapshot.zombies.size() == count &&
                std::any_of(snapshot.zombies.begin(), snapshot.zombies.end(), [](const auto& z) { return z.walking; });
        }, "Wrong active population or no patrol movement");
        for (const auto& zombie : host.snapshotState->zombies)
            if (zombie.id == 0) return zombie.root;
        throw std::runtime_error("Missing fixed guard");
    };
    const auto abandon = [&] {
        control(host, MissionAction::Abandon);
        waitFor([&] {
            poll();
            return host.mission.briefing && guest->mission.briefing && guest->mission.revision == host.mission.revision;
        }, "Failed to return to the briefing");
    };
    const auto guard = start(1, 3);
    guest.emplace(port, replica.fingerprint, true);
    waitFor([&] { poll(); return guest->id && guest->mission.running; }, "Missing late join briefing");
    control(*guest, MissionAction::Ready);
    waitFor([&] {
        poll();
        return !guest->mission.briefing && guest->snapshotState && guest->snapshotState->zombies.size() == 3;
    }, "Late join changed the running population");
    abandon();
    require(start(2, 5) == guard, "A larger party rerolled the session seed");
    abandon();
    guest->network.send(guest->connection, Goodbye{}, true);
    waitFor([&] { poll(); return host.mission.members.size() == 1; }, "Guest did not leave");
    guest.reset();
    require(start(3, 3) == guard, "Retry lost the original layout or retained inactive slots");
}
}

int main(int argc, char** argv) {
    try {
        session_test::require(argc == 4, "Expected test map, version 9 scenario and zombie model");
        scaledScenario(argv[1], argv[2], argv[3]);
        std::cout << "Scaled scenario discovery, deployment, late join and retries passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
