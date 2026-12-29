#include "network.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace multiplayer;
using Clock = std::chrono::steady_clock;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Intercept one message before Network sees it. This lets the test drop a
// particular update on real UDP without racing a random loss simulator.
Message intercept(Network& sender, HSteamNetConnection destination, bool reliable = false) {
    const auto deadline = Clock::now() + std::chrono::seconds(3);
    while (Clock::now() < deadline) {
        require(sender.receive().empty(), "Snapshot control or missing state leaked into gameplay");
        SteamNetworkingMessage_t* raw = nullptr;
        const int count = SteamNetworkingSockets()->ReceiveMessagesOnConnection(destination, &raw, 1);
        require(count >= 0, "Connection closed during recovery");
        if (count) {
            const auto* data = static_cast<const std::uint8_t*>(raw->m_pData);
            std::vector<std::uint8_t> bytes(data, data + raw->m_cbSize);
            const bool ordered = (raw->m_nFlags & k_nSteamNetworkingSend_Reliable) != 0;
            raw->Release();
            require(ordered == reliable, "Wrong reliability for recovery traffic");
            return decode(bytes.data(), bytes.size());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    throw std::runtime_error("Expected snapshot or recovery request never arrived");
}

Message receive(Network& peer) {
    const auto deadline = Clock::now() + std::chrono::seconds(3);
    while (Clock::now() < deadline) {
        auto messages = peer.receive();
        if (!messages.empty()) {
            require(messages.size() == 1, "Recovery control reached the application");
            return std::move(messages.front().second);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    throw std::runtime_error("No application message after recovery");
}

void recovery() {
    Network server(10), client(10);
    server.listen(0, true);
    const auto local = client.connect("127.0.0.1:" + std::to_string(server.listeningPort()));
    HSteamNetConnection peer = k_HSteamNetConnection_Invalid;
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    while (!peer && Clock::now() < deadline) {
        client.receive();
        server.receive();
        for (const auto& event : server.events)
            if (event.state == k_ESteamNetworkingConnectionState_Connected) peer = event.connection;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(peer != k_HSteamNetConnection_Invalid, "Recovery test failed to connect");
    Snapshot state;
    for (std::uint32_t id = 0; id < 64; ++id) state.zombies.emplace_back().id = id;
    const auto sendUpdate = [&] {
        state.tick += 3;
        require(server.send(peer, state, false), "Snapshot send failed");
    };
    const auto acknowledge = [&](std::uint64_t tick) {
        Commands commands;
        commands.snapshotTick = tick;
        require(client.send(local, commands, true), "Cannot send receipt");
        require(std::get<Commands>(receive(server)).snapshotTick == tick, "Wrong snapshot receipt");
    };

    sendUpdate();
    // Decode the initial update in a temporary history, then lose the history
    // after sending its receipt. The normal client has no copy of this tick.
    const auto first = std::get<CompressedSnapshot>(intercept(server, local));
    acknowledge(SnapshotCompression{}.unpack(first).value().tick);
    sendUpdate();
    const auto request = intercept(client, peer, true);
    require(std::holds_alternative<SnapshotResync>(request), "Missing reference did not request resync");
    // Return the intercepted request to the server, followed on the same
    // ordered lane by a delayed acknowledgement of the discarded reference.
    require(client.send(local, request, true), "Cannot forward recovery request");
    acknowledge(3);
    sendUpdate();
    require(!std::get<CompressedSnapshot>(intercept(server, local)).referenceTick,
            "Recovery still depended on the missing tick");
    // Drop that replacement too. Recovery must persist until a fresh receipt.
    sendUpdate();
    auto restored = std::get<Snapshot>(receive(client));
    require(encode(restored) == encode(state), "Repeated independent snapshot did not restore the world");
    acknowledge(restored.tick);
    sendUpdate();
    require(std::get<CompressedSnapshot>(intercept(server, local)).referenceTick == restored.tick,
            "Compression did not resume after recovery");
}
} // namespace

int main() {
    try {
        recovery();
        std::cout << "Recovered missing snapshot reference and lost replacement over UDP\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
