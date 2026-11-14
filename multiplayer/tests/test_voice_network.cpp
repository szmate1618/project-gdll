#include "network.hpp"
#include "server/voice_relay.hpp"
#include "voice_codec.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <thread>

int main() {
    try {
        using namespace multiplayer;
        Network server, alice, bob;
        server.listen(0, true);
        const auto address = "127.0.0.1:" + std::to_string(server.listeningPort());
        const auto a = alice.connect(address), b = bob.connect(address);
        (void)b;
        std::map<HSteamNetConnection, std::uint32_t> players;
        std::map<HSteamNetConnection, VoiceRelay> relays;
        std::uint32_t selfAlice = 0, selfBob = 0;
        VoiceEncoder encoder; VoiceDecoder decoder;
        VoicePcm pcm{};
        for (std::size_t i = 0; i < pcm.size(); ++i)
            pcm[i] = static_cast<std::int16_t>(5000 * std::sin(i * 2 * 3.141592653589793 * 400 / voiceSampleRate));
        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now();
        double next = 0, energy = 0;
        int sent = 0, received = 0, played = 0;
        bool checkedReliable = false;
        while (std::chrono::duration<double>(Clock::now() - start).count() < 5) {
            const double now = std::chrono::duration<double>(Clock::now() - start).count();
            const auto messages = server.receive();
            for (const auto& event : server.events)
                if (event.state == k_ESteamNetworkingConnectionState_Connected && !players.count(event.connection)) {
                    const auto id = static_cast<std::uint32_t>(players.size() + 1);
                    players[event.connection] = id; server.send(event.connection, Welcome{id}, true);
                }
            for (const auto& [connection, message] : messages)
                if (const auto* packet = std::get_if<VoicePacket>(&message)) {
                    const auto accepted = relays[connection].accept(players.at(connection), *packet, now);
                    if (accepted) for (const auto& [recipient, id] : players) {
                        (void)id;
                        if (recipient != connection) server.send(recipient, *accepted, false);
                    }
                }
            for (const auto& [connection, message] : alice.receive()) {
                (void)connection;
                if (const auto* welcome = std::get_if<Welcome>(&message)) selfAlice = welcome->player;
                if (std::holds_alternative<VoicePacket>(message)) throw std::runtime_error("Voice echoed to its sender");
            }
            for (const auto& [connection, message] : bob.receive()) {
                (void)connection;
                if (const auto* welcome = std::get_if<Welcome>(&message)) selfBob = welcome->player;
                if (const auto* packet = std::get_if<VoicePacket>(&message)) {
                    if (packet->player != selfAlice) throw std::runtime_error("Voice sender identity lost over UDP");
                    if (decoder.receive(*packet, now)) ++received;
                }
            }
            if (selfAlice && selfBob && sent < 30 && now >= next) {
                const auto packet = encoder.process(pcm, {}, true).front();
                if (!checkedReliable) {
                    bool rejected = false;
                    try { alice.send(a, packet, true); } catch (const std::invalid_argument&) { rejected = true; }
                    if (!rejected) throw std::runtime_error("Voice must reject reliable transport");
                    checkedReliable = true;
                }
                alice.send(a, packet, false); ++sent; next = now + .02;
            }
            for (int i = 0; i < 6; ++i) {
                const auto decoded = decoder.pull(now);
                if (!decoded) break;
                ++played;
                for (const auto sample : *decoded) energy += double(sample) * sample;
            }
            if (sent >= 20 && received >= 15 && played >= 12 && energy > 1e6) {
                std::cout << "Opus voice crossed real UDP connections, server relay and decoder\n"; return 0;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        throw std::runtime_error("Voice UDP loopback timed out");
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
