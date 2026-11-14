#include "protocol.hpp"
#include "server/voice_relay.hpp"
#include <iostream>
#include <stdexcept>
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F run) {
    bool rejected = false;
    try { run(); } catch (const std::exception&) { rejected = true; }
    require(rejected, "Malformed voice message must be rejected");
}
}
int main() {
    try {
        using namespace multiplayer;
        VoicePacket packet{0, 42, {0xf8, 0xff, 0xfe}};
        auto bytes = encode(packet);
        const auto restored = std::get<VoicePacket>(decode(bytes.data(), bytes.size()));
        require(restored.opus == packet.opus && restored.sequence == 42 && !restored.player, "Voice wire round-trip lost fields");
        rejects([&] { decode(bytes.data(), bytes.size() - 1); });
        rejects([&] { encode(VoicePacket{}); });
        rejects([&] { encode(VoicePacket{0, 0, std::vector<std::uint8_t>(maxVoicePacketBytes + 1)}); });
        const VoiceRoster roster{{{1, "Alice"}, {2, "Bob"}}};
        bytes = encode(roster);
        const auto peers = std::get<VoiceRoster>(decode(bytes.data(), bytes.size()));
        require(peers.players.size() == 2 && peers.players[1].name == "Bob", "Voice roster must retain participant names");
        rejects([&] { encode(VoiceRoster{{{1, "Alice"}, {1, "Bob"}}}); });
        VoiceRelay relay;
        require(!relay.accept(0, packet, 0), "Unjoined clients must not relay voice");
        auto spoof = packet; spoof.player = 99;
        require(!relay.accept(1, spoof, 0), "Clients must not impersonate another speaker");
        const auto accepted = relay.accept(7, packet, 0);
        require(accepted && accepted->player == 7 && accepted->opus == packet.opus, "Server must authenticate sender without modifying encoded speech");
        for (int i = 0; i < 7; ++i) require(relay.accept(7, packet, 0).has_value(), "Small capture bursts must be allowed");
        require(!relay.accept(7, packet, 0), "Voice floods must be bounded");
        require(relay.accept(7, packet, .02).has_value(), "Normal voice cadence must recover after a burst");
        VoiceRelay continuous;
        for (int i = 0; i < 500; ++i) require(continuous.accept(7, packet, i * .02).has_value(), "Continuous normal speech must not be rate limited");
        std::cout << "Voice protocol and authenticated relay tests passed\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
