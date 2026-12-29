#include "server/runtime.hpp"
#include "network.hpp"
#include <iostream>
#include <stdexcept>

namespace {
std::string fingerprint;
int phase = 0, forwarded = 0, rosters = 0;
bool rejectedUnjoined = false;
constexpr HSteamNetConnection alice = 101, bob = 102, unjoined = 103;
}
// Script real server membership and voice messages; no microphone or display.
namespace multiplayer {
Network::Network(float, float) {}
Network::~Network() = default;
bool Network::sendReport(HSteamNetConnection, std::string_view) { return false; }
std::string Network::failureStats(HSteamNetConnection) const { return {}; }
void Network::listen(std::uint16_t, bool, std::size_t) {}
std::uint16_t Network::listeningPort() const { return 27020; }
std::vector<std::pair<HSteamNetConnection, Message>> Network::receive() {
    events.clear();
    switch (phase++) {
    case 0:
        for (const auto c : {alice, bob, unjoined}) events.push_back({c, k_ESteamNetworkingConnectionState_Connecting, {}});
        return {{alice, Hello{fingerprint, "Alice"}}, {bob, Hello{fingerprint, "Bob"}}};
    case 1:
        return {{alice, VoicePacket{0, 42, {0xf8, 0xff, 0xfe}}},
                {bob, VoicePacket{999, 43, {0xf8, 0xff, 0xfe}}},
                {unjoined, VoicePacket{0, 44, {0xf8, 0xff, 0xfe}}}};
    case 2:
        if (forwarded != 1 || !rejectedUnjoined) throw std::runtime_error("Voice must relay only from authenticated connections");
        return {{alice, Goodbye{}}};
    default: return {};
    }
}
bool Network::send(HSteamNetConnection c, const Message& message, bool reliable) {
    if (const auto* packet = std::get_if<VoicePacket>(&message)) {
        if (c != bob || packet->player != 1 || packet->sequence != 42 || reliable)
            throw std::runtime_error("Voice was echoed, spoofed, changed or delivered reliably");
        ++forwarded;
    }
    if (const auto* roster = std::get_if<VoiceRoster>(&message)) {
        if (!reliable) throw std::runtime_error("Voice membership must be reliable");
        if (phase >= 3 && (roster->players.size() != 1 || roster->players[0].name != "Bob"))
            throw std::runtime_error("Departed speaker remained in the voice roster");
        ++rosters;
    }
    return true;
}
bool Network::sendPose(HSteamNetConnection c, const CorpsePose& pose, RagdollPosePackets&) {
    return send(c, pose, true);
}
void Network::close(HSteamNetConnection c, const std::string&, int) { if (c == unjoined) rejectedUnjoined = true; }
}
int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Expected test map");
        multiplayer::Options options; options.map = argv[1];
        options.trees = options.forests = options.cars = false;
        options.zombieCount = options.dogCount = 0;
        fingerprint = multiplayer::Scene(options).fingerprint;
        multiplayer::ServerOptions server; server.scene = options;
        multiplayer::runServer(server, {}, [] { return phase >= 4; });
        if (forwarded != 1 || rosters < 4) throw std::runtime_error("Server voice relay or roster updates missing");
        std::cout << "Server session voice routing tests passed\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
