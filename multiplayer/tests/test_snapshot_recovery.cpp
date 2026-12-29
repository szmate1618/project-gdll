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

Message receive(Network& peer, Network* sender = nullptr) {
    const auto deadline = Clock::now() + std::chrono::seconds(3);
    while (Clock::now() < deadline) {
        if (sender) sender->receive(); // Pump any remaining fragments.
        auto messages = peer.receive();
        if (!messages.empty()) {
            require(messages.size() == 1, "Recovery control reached the application");
            return std::move(messages.front().second);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    throw std::runtime_error("No application message after recovery");
}

struct Connection {
    HSteamNetConnection local, peer;
};

Connection connectPeer(Network& server, Network& client) {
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
    return {local, peer};
}

Snapshot crowd() {
    Snapshot state;
    for (std::uint32_t id = 0; id < 64; ++id) state.zombies.emplace_back().id = id;
    return state;
}

void recovery() {
    Network server(10), client(10);
    server.listen(0, true);
    const auto connection = connectPeer(server, client);
    const auto local = connection.local, peer = connection.peer;
    auto state = crowd();
    const auto sendUpdate = [&] {
        state.tick += 3;
        require(server.send(peer, state, false), "Snapshot send failed");
    };
    const auto acknowledge = [&](std::uint64_t tick, std::uint32_t attempt = 0) {
        Commands commands;
        commands.snapshotTick = tick;
        commands.missionAttempt = attempt;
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

    // The world ignores commands from a different mission attempt. Even a
    // matching tick in one of those commands must not establish a dictionary.
    state.missionAttempt = 2;
    sendUpdate();
    const auto restart = std::get<Snapshot>(receive(client));
    acknowledge(restart.tick, 1);
    sendUpdate();
    require(!std::get<CompressedSnapshot>(intercept(server, local)).referenceTick,
            "A receipt from the wrong mission attempt enabled dictionary compression");
    acknowledge(restart.tick, 2);
    sendUpdate();
    require(std::get<CompressedSnapshot>(intercept(server, local)).referenceTick == restart.tick,
            "A valid mission receipt did not enable dictionary compression");
}

// A reliable marker in each direction puts the old packet before the
// client's reply. Any unwanted resync would arrive before that reply.
void replayObsolete(Network& server, Network& client, Connection connection,
                    const CompressedSnapshot& delayed, const char* failure) {
    require(server.send(connection.peer, delayed, true) && server.send(connection.peer, Welcome{1}, true),
            "Cannot replay late update");
    require(std::holds_alternative<Welcome>(receive(client)), "Obsolete update reached gameplay");
    require(client.send(connection.local, Commands{}, true), "Cannot mark end of late update handling");
    require(std::holds_alternative<Commands>(intercept(client, connection.peer, true)), failure);
}

void recoveryBursts() {
    Network server(10), client(10), other(10);
    server.listen(0, true);
    const auto a = connectPeer(server, client);
    const auto b = connectPeer(server, other);
    auto state = crowd();
    state.tick = 3;
    require(server.send(b.peer, state, false), "Cannot seed second client");
    Commands receipt;
    receipt.snapshotTick = std::get<Snapshot>(receive(other)).tick;
    require(other.send(b.local, receipt, true), "Cannot confirm second client's state");
    require(std::get<Commands>(receive(server)).snapshotTick == 3, "Missing second client's receipt");

    // Both clients use the same tick numbers with different world contents.
    // Lose the first client's dictionary twice on the same connection.
    state.zombies.front().root[3].x = 20;
    for (int round = 0; round < 2; ++round) {
        auto earlier = state;
        --earlier.tick;
        require(server.send(a.peer, earlier, false), "Cannot send earlier standalone update");
        const auto delayed = std::get<CompressedSnapshot>(intercept(server, a.local));
        require(!delayed.referenceTick, "Expected standalone update before receipt");
        require(server.send(a.peer, state, false), "Cannot seed first client");
        const auto initial = std::get<CompressedSnapshot>(intercept(server, a.local));
        require(!initial.referenceTick, "First client inherited an unconfirmed dictionary");
        ++state.tick;
        require(server.send(a.peer, state, false), "Cannot send second standalone update");
        const auto second = std::get<CompressedSnapshot>(intercept(server, a.local));

        const auto loseReference = [&](const CompressedSnapshot& reference) {
            receipt.snapshotTick = SnapshotCompression{}.unpack(reference).value().tick;
            require(client.send(a.local, receipt, true), "Cannot confirm discarded state");
            require(std::get<Commands>(receive(server)).snapshotTick == receipt.snapshotTick,
                    "Missing receipt for the discarded update");
            state.tick += 3;
            require(server.send(a.peer, state, false), "Cannot send dependent update");
            auto dependent = std::get<CompressedSnapshot>(intercept(server, a.local));
            require(dependent.referenceTick == receipt.snapshotTick, "Expected dependency on discarded state");
            return dependent;
        };
        const auto missing = loseReference(initial);
        const auto alsoMissing = loseReference(second);

        // Replay the missing update on the ordered lane. Markers in each
        // direction delimit the burst without a timing-based silence check.
        require(server.send(a.peer, missing, true), "Cannot start recovery burst");
        require(server.send(a.peer, delayed, true), "Cannot replay earlier update");
        require(encode(receive(client)) == encode(earlier), "Earlier standalone state changed in transit");
        require(server.send(a.peer, missing, true) && server.send(a.peer, alsoMissing, true),
                "Cannot replay updates with different missing references");
        require(server.send(a.peer, Welcome{1}, true), "Cannot finish recovery burst");
        require(std::holds_alternative<Welcome>(receive(client)), "Dependent update reached gameplay");
        require(client.send(a.local, receipt, true), "Cannot mark end of recovery requests");
        const auto request = intercept(client, a.peer, true);
        require(std::holds_alternative<SnapshotResync>(request), "New reference failure was suppressed");
        require(std::holds_alternative<Commands>(intercept(client, a.peer, true)), "Duplicate recovery request");
        require(client.send(a.local, request, true) && client.send(a.local, receipt, true), "Cannot relay resync");
        require(std::holds_alternative<Commands>(receive(server)), "Recovery request reached gameplay");
        state.tick += 3;
        require(server.send(a.peer, state, false), "Cannot send independent recovery");
        require(encode(receive(client)) == encode(state), "Independent recovery changed world state");
        replayObsolete(server, client, a, missing, "Late duplicate restarted a completed recovery");
        replayObsolete(server, client, a, alsoMissing, "Second reference restarted a completed recovery");
        state.tick += 3;
    }

    auto unaffected = crowd();
    unaffected.tick = state.tick;
    require(server.send(b.peer, unaffected, false), "Cannot update second client");
    const auto packet = std::get<CompressedSnapshot>(intercept(server, b.local));
    require(packet.referenceTick == 3, "One client's recovery cleared another client's dictionary");
    require(server.send(b.peer, packet, false), "Cannot forward second client's update");
    require(encode(receive(other)) == encode(unaffected), "Second client's world changed during recovery");
}

void lateDependent(bool restart) {
    Network server(10), client(10);
    server.listen(0, true);
    const auto connection = connectPeer(server, client);
    auto state = crowd();
    const auto sendUpdate = [&] {
        require(server.send(connection.peer, state, false), "Cannot send update for reordering test");
    };
    const auto accept = [&] {
        const auto received = std::get<Snapshot>(receive(client));
        require(encode(received) == encode(state), "Wrong state before late packet");
        Commands receipt;
        receipt.snapshotTick = received.tick;
        receipt.missionAttempt = received.missionAttempt;
        require(client.send(connection.local, receipt, true), "Cannot acknowledge current state");
        require(std::get<Commands>(receive(server)).snapshotTick == received.tick, "Receipt lost");
    };
    state.missionAttempt = 1;
    state.tick = 3;
    sendUpdate();
    accept();
    state.tick = 6;
    sendUpdate();
    const auto delayed = std::get<CompressedSnapshot>(intercept(server, connection.local));
    require(delayed.referenceTick == 3, "Expected dependent update to delay");

    // The old dictionary is now gone for a legitimate reason. A late
    // packet that used it cannot advance the replica or require a reset.
    state.tick = restart ? 9 : 186;
    if (restart) ++state.missionAttempt;
    sendUpdate();
    accept();
    replayObsolete(server, client, connection, delayed,
                   restart ? "Previous mission triggered a fresh resync" : "Expired reference triggered a fresh resync");
    state.tick += 3;
    sendUpdate();
    require(std::get<CompressedSnapshot>(intercept(server, connection.local)).referenceTick == state.tick - 3,
            "A late packet interrupted current compression");
}

void expectRejection(Network& receiver, HSteamNetConnection connection) {
    const auto deadline = Clock::now() + std::chrono::seconds(3);
    while (Clock::now() < deadline) {
        require(receiver.receive().empty(), "Invalid snapshot traffic reached gameplay");
        for (const auto& event : receiver.events)
            if (event.connection == connection && event.state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally) {
                require(event.endReason == malformedMessage && !canReconnect(event.endReason) &&
                    event.reason == "Malformed or incompatible message", "Wrong rejection category for malformed traffic");
                return;
            }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    throw std::runtime_error("Invalid snapshot traffic was not rejected");
}

void transportValidation() {
    Network server(10), client(10), other(10);
    server.listen(0, true);
    const auto a = connectPeer(server, client);
    const auto b = connectPeer(server, other);

    Snapshot state;
    state.tick = 3;
    for (std::uint32_t i = 0; i < maxZombieUpdatesPerSnapshot; ++i) {
        auto& zombie = state.zombies.emplace_back();
        zombie.id = i;
        zombie.root[3].x = float(i % 97);
    }
    require(SnapshotCompression{}.pack(state).size() > fragmentBytes, "Expected multiple datagrams");
    require(server.send(a.peer, state, false), "Cannot send fragmented snapshot");
    require(encode(receive(client, &server)) == encode(state), "Fragmented snapshot changed on the wire");

    // Both messages are valid in the opposite direction. Reject the
    // offending endpoint while the other connection remains usable.
    require(client.send(a.local, crowd(), false), "Cannot send unauthorized snapshot");
    expectRejection(server, a.peer);
    require(server.send(b.peer, state, false), "First rejection closed the other connection");
    require(encode(receive(other, &server)) == encode(state), "Other connection lost world state");
    require(server.send(b.peer, SnapshotResync{}, true), "Cannot send unexpected resync");
    expectRejection(other, b.local);
}
} // namespace

int main() {
    try {
        recovery();
        recoveryBursts();
        lateDependent(true);
        lateDependent(false);
        transportValidation();
        std::cout << "Snapshot recovery, peer isolation and transport validation passed over UDP\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
