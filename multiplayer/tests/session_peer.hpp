#pragma once
#include "network.hpp"
#include "server/runtime.hpp"
#include <chrono>
#include <stdexcept>
#include <thread>

namespace session_test {
using Clock = std::chrono::steady_clock;
inline void require(bool value, const std::string& message) { if (!value) throw std::runtime_error(message); }
template<class Predicate> void waitFor(Predicate predicate, const char* message) {
    const auto deadline = Clock::now() + std::chrono::seconds(8);
    while (!predicate()) {
        require(Clock::now() < deadline, message);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}
inline std::uint16_t ready(multiplayer::LocalServer& server) {
    waitFor([&] { const auto state = server.state(); return state.port || state.finished; }, "Server did not finish startup");
    const auto state = server.state();
    require(state.error.empty() && state.port && !state.finished, "Server startup: " + state.error);
    return state.port;
}
struct Peer {
    multiplayer::Network network;
    HSteamNetConnection connection;
    multiplayer::Hello hello;
    multiplayer::ResumeToken token{};
    std::string ended;
    int endReason=0;
    std::size_t population = 0, snapshots = 0;
    std::uint32_t id = 0;
    std::uint64_t tick = 0;
    viewer::SleepPlanState sleep;
    multiplayer::MissionStatus mission;
    std::optional<multiplayer::Snapshot> snapshotState;
    Peer(std::uint16_t port, std::string identity, bool briefing = false,
         multiplayer::ResumeToken resume = {}, std::uint32_t attempt = 0) :
        connection(network.connect("127.0.0.1:" + std::to_string(port))), hello{std::move(identity), {}, briefing, resume, attempt} {}
    void poll() {
        const auto messages = network.receive();
        for (const auto& event : network.events) {
            if (event.connection != connection) continue;
            if (event.state == k_ESteamNetworkingConnectionState_Connected)
                network.send(connection, hello, true);
            if (event.state == k_ESteamNetworkingConnectionState_ClosedByPeer ||
                event.state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally) {
                ended = event.reason;
                endReason = event.endReason;
            }
        }
        for (const auto& [c, message] : messages) {
            (void)c;
            if (const auto* welcome = std::get_if<multiplayer::Welcome>(&message)) { id = welcome->player; token = welcome->token; }
            if (const auto* status=std::get_if<multiplayer::MissionStatus>(&message)) mission=*status;
            if (const auto* setups=std::get_if<multiplayer::ZombieSetups>(&message)) {
                multiplayer::ZombieSetupAck ack;
                for (const auto& setup : setups->zombies) ack.zombies.push_back({setup.id,setup.version});
                network.send(connection,ack,true);
            }
            if (const auto* snapshot = std::get_if<multiplayer::Snapshot>(&message)) {
                if (snapshot->tick < tick) continue;
                ++snapshots; population = snapshot->players.size(); tick = snapshot->tick; sleep = snapshot->sleepPlan;
                snapshotState=*snapshot;
            }
        }
    }
};
} // namespace session_test
