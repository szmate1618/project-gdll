#include "client/connection.hpp"
#include "client/hosted_session.hpp"
#include "server/replication.hpp"
#include "server/runtime.hpp"
#include "network.hpp"
#include <chrono>
#include <iostream>
#include <map>
#include <stdexcept>

namespace {
using namespace multiplayer;
using Clock = std::chrono::steady_clock;
constexpr HSteamNetConnection affected = 1, healthy = 2, briefing = 3;
std::string fingerprint;
Snapshot oversized;
bool joined = false, recovered = false, healthyDuringFailure = false, healthyAfterClose = false;
std::optional<Clock::time_point> firstFailure, persistentFailure;
std::map<HSteamNetConnection, Network::Event> closed;
bool injectErrors = false, deliveredAfterErrors = false;
int affectedSnapshots = 0;
Welcome interrupted;
constexpr HSteamNetConnection replacement = 4;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

Snapshot oneByteOverLimit() {
    // Fill the complete player data that replication measures before it adds
    // optional actors. Keep each player's list and each individual string legal.
    Snapshot state;
    state.players.resize(2);
    state.players[0].id = 1;
    state.players[1].id = 2;
    auto& first = state.players[0].inventoryPlacements;
    auto& second = state.players[1].inventoryPlacements;
    first.emplace_back();
    const auto base = encode(state).size();
    const viewer::ItemPlacement placement{std::string(160, 'x')};
    second.push_back(placement);
    const auto perPlacement = encode(state).size() - base;
    const auto count = (maxMessageBytes - base) / perPlacement;
    first.resize(1 + count / 2, placement);
    second.resize(count - count / 2, placement);
    auto& padding = first.front().storage;
    padding.assign(maxMessageBytes - encode(state).size(), 'x');
    const auto exact = encode(state);
    require(exact.size() == maxMessageBytes &&
            std::get<Snapshot>(decode(exact.data(), exact.size())).players.back().inventoryPlacements.size() == second.size(),
            "A complete snapshot at the byte limit must round-trip");
    padding.push_back('x');
    try { (void)encode(state); }
    catch (const OutgoingMessageTooLarge&) { return state; }
    throw std::runtime_error("One byte over the limit was accepted");
}
}

// Exercise the shared server loop and real codec with an in-process transport.
namespace multiplayer {
Network::Network(float, float) {}
Network::~Network() = default;
bool Network::sendReport(HSteamNetConnection, std::string_view) { return false; }
std::string Network::failureStats(HSteamNetConnection) const { return {}; }
void Network::listen(std::uint16_t, bool, std::size_t) {}
std::uint16_t Network::listeningPort() const { return 27020; }
HSteamNetConnection Network::connect(const std::string&) { return affected; }
std::vector<std::pair<HSteamNetConnection, Message>> Network::receive() {
    events.clear();
    events.swap(pendingEvents_);
    if (injectErrors && closed.count(affected) && !connections_.count(replacement)) {
        connections_.insert(replacement);
        events.push_back({replacement, k_ESteamNetworkingConnectionState_Connecting, {}});
        return {{replacement, Hello{fingerprint, {}, false, interrupted.token, 1}}};
    }
    if (joined) return {};
    joined = true;
    for (const auto c : {affected, healthy, briefing}) {
        connections_.insert(c);
        events.push_back({c, k_ESteamNetworkingConnectionState_Connecting, {}});
    }
    return {{affected, Hello{fingerprint}}, {healthy, Hello{fingerprint}}, {briefing, Hello{fingerprint, {}, true}}};
}
bool Network::send(HSteamNetConnection c, const Message& message, bool) {
    if (!connections_.count(c)) return false;
    const auto* snapshot = std::get_if<Snapshot>(&message);
    if (injectErrors) {
        if (const auto* welcome = std::get_if<Welcome>(&message); welcome && c == affected)
            interrupted = *welcome;
        if (snapshot && c == affected && ++affectedSnapshots == 2)
            throw std::runtime_error("Injected periodic snapshot failure");
        if (c == briefing && std::holds_alternative<MissionStatus>(message))
            throw std::runtime_error("Injected mission update failure");
        if (snapshot && c == replacement && snapshot->players.size() == 2 &&
            snapshot->players.front().id == interrupted.player) recovered = true;
        if (snapshot && c == healthy && recovered && closed.count(briefing)) deliveredAfterErrors = true;
        (void)encode(message);
        return true;
    }
    if (snapshot && c == affected) {
        const auto now = Clock::now();
        if (!firstFailure) firstFailure = now;
        if (!recovered && now - *firstFailure >= std::chrono::milliseconds(250)) {
            recovered = true;
        } else {
            if (recovered && !persistentFailure) persistentFailure = now;
            (void)encode(oversized);
            throw std::runtime_error("Oversized snapshot unexpectedly fit");
        }
    } else if (snapshot && c == healthy) {
        if (persistentFailure && !closed.count(affected)) healthyDuringFailure = true;
        if (closed.count(affected) && snapshot->players.size() == 1) healthyAfterClose = true;
    }
    (void)encode(message);
    return true;
}
bool Network::sendPose(HSteamNetConnection c, const CorpsePose& pose, RagdollPosePackets&) {
    return send(c, pose, true);
}
void Network::close(HSteamNetConnection c, const std::string& reason, int endReason) {
    if (!connections_.erase(c)) return;
    if (c == affected && !injectErrors)
        require(persistentFailure && Clock::now() - *persistentFailure >= std::chrono::seconds(2),
                "A successful snapshot did not reset the peer's grace period");
    Event event{c, k_ESteamNetworkingConnectionState_ProblemDetectedLocally, reason, endReason};
    closed.emplace(c, event);
    pendingEvents_.push_back(event);
}
}

int main(int argc, char** argv) {
    try {
        require(argc == 2, "Test asset argument missing");
        oversized = oneByteOverLimit();
        ServerOptions options;
        options.scene.map = argv[1];
        options.scene.trees = options.scene.forests = false;
        options.scene.zombieCount = 0;
        options.scene.seconds = 6;
        options.briefingTitle.assign(257, 'x');
        {
            Scene scene(options.scene);
            fingerprint = scene.fingerprint;
            try {
                (void)Replication{}.snapshot(scene, glm::vec3(0), oversized);
                throw std::runtime_error("An oversized base snapshot passed replication's size check");
            } catch (const OutgoingMessageTooLarge&) {}
        }
        runServer(options, {}, [] { return healthyAfterClose; });
        require(recovered && healthyDuringFailure && healthyAfterClose, "A size failure stalled another player's updates");
        require(closed.size() == 2 && closed.at(affected).endReason == outgoingSizeLimit &&
                closed.at(briefing).endReason == outgoingSizeLimit, "A size failure closed the wrong connection");

        Network local;
        ClientConnection host(local, "", Hello{fingerprint});
        bool hosting = false;
        runHostingClient([&] { host.event(closed.at(affected), 0); }, [&](const std::string& reason) {
            hosting = reason.find("256 KiB") != std::string::npos;
            return false;
        });
        require(hosting && !host.recovering(), "The host client lost the size-limit reason or stopped hosting");
        injectErrors = true;
        joined = recovered = false;
        closed.clear();
        options.briefingTitle = "Recovery";
        runServer(options, {}, [] { return deliveredAfterErrors; });
        require(deliveredAfterErrors && closed.size() == 2 &&
                closed.at(affected).endReason == interruptedConnection &&
                closed.at(briefing).endReason == interruptedConnection,
                "A periodic update failed to isolate or restore the affected player");
        std::cout << "Message size boundary, snapshot recovery and peer isolation passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
