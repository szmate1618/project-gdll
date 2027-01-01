#include "session_peer.hpp"
#include "client/connection.hpp"
#include "client/session.hpp"
#include "client/hosted_session.hpp"
#include "server/player_sessions.hpp"
#include <algorithm>
#include <iostream>

namespace {
using namespace multiplayer;
using namespace session_test;

void reservationDeadline() {
    using namespace std::chrono;
    PlayerSessions slots;
    const auto start = Clock::time_point{};
    const auto token = slots.join(1, 11);
    slots.interrupt(1, start);
    Hello hello{{}, {}, false, token, 1};
    auto unknown = hello;
    unknown.token[0] ^= 1;
    require(!slots.resume(unknown, 12, start), "Another token claimed the reserved player");
    const auto cutoff = start + 30s;
    const auto accepted = cutoff - 100ms;
    require(slots.expired(accepted).empty(), "Lost slot expired early");
    require(slots.resume(hello, 12, accepted).has_value(), "Last-second resume failed");
    require(!slots.resume(hello, 13, accepted), "Late handshake replaced a newer socket");
    ++hello.attempt;
    require(!slots.resume(hello, 13, cutoff), "A new socket took over at the admission cutoff");
    require(slots.expired(cutoff + 100ms).empty(), "Accepted socket lost its player before its first input");
    slots.confirm(1);
    require(slots.expired(cutoff + 10s).empty(), "A confirmed player expired");

    slots.interrupt(1, start + 40s);
    const auto acceptedAgain = accepted + 40s;
    require(slots.resume(hello, 13, acceptedAgain).has_value(), "Second interruption lost its reconnect window");
    const auto confirmationEnds = acceptedAgain + 5s;
    require(slots.expired(confirmationEnds - 1ms).empty() &&
            slots.expired(confirmationEnds) == std::vector<std::uint32_t>{1},
            "An unconfirmed socket must expire five seconds after its late admission");
    slots.leave(1);

    hello.token = slots.join(2, 21);
    slots.interrupt(2, start);
    require(slots.resume(hello, 22, accepted).has_value(), "Could not resume the dropped-handshake fixture");
    slots.interrupt(2, cutoff + 1ms);
    ++hello.attempt;
    require(slots.expired(cutoff + 1ms) == std::vector<std::uint32_t>{2} &&
            !slots.resume(hello, 23, cutoff + 1ms), "Losing the accepted socket extended admission");
}

const PlayerState* playerState(const Peer& peer, std::uint32_t id) {
    if (peer.snapshotState)
        for (const auto& player : peer.snapshotState->players) if (player.id == id) return &player;
    return nullptr;
}
void retainedPlayer(const ServerOptions& options, const std::string& fingerprint) {
    LocalServer server(options, {true, 1});
    const auto port = ready(server);
    Network network;
    ClientConnection link(network, "127.0.0.1:" + std::to_string(port), {fingerprint});
    Welcome identity;
    std::optional<PlayerState> state;
    std::uint32_t attempt = 0;
    const auto receive = [&](double now) {
        link.update(now);
        auto messages = network.receive();
        for (const auto& event : network.events) link.event(event, now);
        return messages;
    };
    const auto poll = [&](double now) {
        for (const auto& [c, message] : receive(now)) {
            if (c != link.handle()) continue;
            if (const auto* welcome = std::get_if<Welcome>(&message)) {
                link.accept(*welcome, now);
                identity = *welcome;
            }
            if (const auto* snapshot = std::get_if<Snapshot>(&message); snapshot && link.welcomed()) {
                require(snapshot->players.size() == 1 && snapshot->players.front().id == identity.player,
                        "Snapshot contains a different or duplicate player");
                state = snapshot->players.front();
                attempt = snapshot->missionAttempt;
                link.receivedPlayerState();
            }
        }
    };
    waitFor([&] { poll(0); return state.has_value(); }, "Player never spawned");
    const auto origin = state->movement.feet;
    require(state->inventoryState.has_value(), "Missing starting inventory");
    const auto& stacks = state->inventoryState->items;
    const auto rounds = std::find_if(stacks.begin(), stacks.end(), [](const auto& item) {
        return item.prototype == "pistol_rounds";
    });
    require(rounds != stacks.end(), "Missing pistol ammunition");
    const auto stackId = rounds->id;
    for (unsigned batch = 0; batch < 4; ++batch) {
        Commands inputs;
        inputs.missionAttempt = attempt;
        for (unsigned i = 0; i < 30; ++i) {
            auto& c = inputs.commands.emplace_back();
            c.sequence = batch * 30 + i + 1;
            c.movement.forward = batch == 3 ? 0 : 1;
            c.flashlight = false;
            if (c.sequence == 1) {
                using Action = viewer::InventoryDragActionKind;
                c.inventoryActions = {{Action::PickUp, stackId, ""}, {Action::DropGround, stackId, ""}};
            }
        }
        require(network.send(link.handle(), inputs, true), "Could not move player or drop inventory");
    }
    // Observe the server's committed drop on the wire, but discard the acknowledgements before client playback.
    std::optional<PlayerState> committed;
    waitFor([&] {
        for (const auto& [c, message] : receive(0)) {
            const auto* snapshot = std::get_if<Snapshot>(&message);
            if (c == link.handle() && snapshot && snapshot->players.at(0).resolved == 120)
                committed = snapshot->players.front();
        }
        return committed.has_value();
    }, "Player inputs were not resolved");
    const auto& before = *committed;
    require(state->resolved == 0 && state->inventoryState &&
        std::any_of(state->inventoryState->items.begin(), state->inventoryState->items.end(),
            [&](const auto& item) { return item.id == stackId; }), "Client already observed the inventory drop");
    require(glm::distance(origin, before.movement.feet) > .5f, "Player did not move away from spawn");
    require(before.inventoryState &&
        std::none_of(before.inventoryState->items.begin(), before.inventoryState->items.end(),
            [&](const auto& item) { return item.id == stackId; }), "Player did not drop the ammunition stack");
    link.interrupt("Lost link", 0);
    Peer other(port, fingerprint);
    waitFor([&] { other.poll(); return !other.ended.empty(); }, "Unrelated join took the reserved slot");
    require(other.ended == "Server full", "Unexpected reserved-slot rejection");
    // The server accepts the last request, but its Welcome and state reach the client after second 30.
    std::optional<Welcome> delayedWelcome;
    waitFor([&] {
        for (const auto& [c, message] : receive(25.0))
            if (const auto* welcome = std::get_if<Welcome>(&message); c == link.handle() && welcome)
                delayedWelcome = *welcome;
        return delayedWelcome.has_value();
    }, "Server did not accept the final reconnect request");
    const auto resumed = link.handle();
    link.update(30.1);
    link.accept(*delayedWelcome, 30.1);
    waitFor([&] { poll(32.0); return !link.recovering(); }, "Returning player never received state");
    const auto& after = *state;
    require(resumed == link.handle() && glm::distance(after.movement.feet, before.movement.feet) < .03f,
            "Reconnection replaced the accepted socket or moved the player");
    require(!before.flashlight && !after.flashlight, "Neutralizing input toggled the player's flashlight");
    require(after.inventoryState && after.inventoryState->items.size() == before.inventoryState->items.size() &&
            after.inventoryState->hotbar == before.inventoryState->hotbar, "Reconnection replaced the player's inventory");
    for (std::size_t i = 0; i < before.inventoryState->items.size(); ++i) {
        const auto& a = after.inventoryState->items[i];
        const auto& b = before.inventoryState->items[i];
        require(a.id == b.id && a.quantity == b.quantity && a.placement.storage == b.placement.storage &&
                a.placement.x == b.placement.x && a.placement.y == b.placement.y && a.placement.rotation == b.placement.rotation,
                "Owned items, quantities or placements changed");
    }
    Command command; command.sequence = 1;
    network.send(resumed, Commands{{command},0,{},attempt}, true);
    waitFor([&] { poll(32.1); return state->resolved == 1; }, "Resumed input was not acknowledged");
    // One-way loss can leave the old socket connected even in a full lobby.
    Peer replacement(port, fingerprint, false, identity.token, 2);
    std::string ended;
    waitFor([&] {
        network.receive();
        for (const auto& event : network.events)
            if (event.connection == resumed && event.state == k_ESteamNetworkingConnectionState_ClosedByPeer) ended = event.reason;
        replacement.poll();
        return replacement.id && !ended.empty();
    }, "Stale socket blocked resume");
    require(replacement.id == identity.player && ended == "Connection replaced", "Old socket retained ownership");
    replacement.network.send(replacement.connection, Goodbye{}, true);
    waitFor([&] { replacement.poll(); return !replacement.ended.empty(); }, "Explicit leave failed");
    Peer departed(port, fingerprint, false, identity.token, 3);
    waitFor([&] { departed.poll(); return !departed.ended.empty(); }, "Explicit leave retained a resume token");
    require(!departed.id && departed.ended.find("unavailable") != std::string::npos, "Departed player was silently respawned");
}

void hostClientError(const ServerOptions& options, const std::string& fingerprint) {
    LocalServer server(options, {true, 2});
    const auto port = ready(server);
    Peer guest(port, fingerprint);
    waitFor([&] { guest.poll(); return guest.id && guest.snapshots; }, "Guest did not join");
    auto client = options.scene;
    client.headless = client.bot = true;
    client.seconds = 2;
    client.address = "127.0.0.1:" + std::to_string(port);
    HostRejoin hostRejoin;
    LocalSession local;
    local.hostRejoin = &hostRejoin;
    unsigned screens = 0;
    bool resumed = false;
    std::uint32_t host = 0;
    const auto check = [&] {
        guest.poll();
        if (guest.population != 2) return;
        for (const auto& player : guest.snapshotState->players) {
            if (player.id == guest.id || !player.resolved) continue;
            if (!screens) {
                host = player.id;
                throw std::runtime_error("Injected host frame error");
            }
            if (player.id == host && player.resolved > 10) resumed = true;
        }
    };
    runHostingClient([&] {
        runClientSession(client, nullptr, [&](const std::string&) { return screens != 1; }, check, {}, nullptr, local);
    }, [&](const std::string& reason) {
        require(++screens <= 2 && reason.find(screens == 1 ? "Injected host frame error" : "Rejoin cancelled") !=
                std::string::npos, "Unexpected hosting screen: " + reason);
        const auto tick = guest.tick;
        waitFor([&] { guest.poll(); return guest.tick > tick + 6; }, "Host screen stopped guest updates");
        require(!server.state().finished && guest.ended.empty() && guest.population == 2,
                "Failed host frame or cancelled retry removed a player");
        local.rejoiningHost = true;
        return true;
    });
    require(screens == 2 && resumed && !hostRejoin.identity.player, "Host failed to resume or leave cleanly");
}

void localClientTimeout(const ServerOptions& options, const std::string& fingerprint, bool expire) {
    LocalServer server(options, {true, 2});
    const auto port = ready(server);
    Peer guest(port, fingerprint);
    waitFor([&] { guest.poll(); return guest.id && guest.snapshots; }, "Guest did not join");
    auto client = options.scene;
    client.headless = true; client.bot = true; client.seconds = expire ? 54 : 14;
    client.address = "127.0.0.1:" + std::to_string(port);
    std::uint32_t local = 0;
    bool stalled = false, sawRecovery = false, resumedInput = false, freshJoin = false, sawNewPlayer = false;
    auto lastHeartbeat = Clock::now();
    const auto pollGuest = [&] {
        guest.poll();
        require(guest.ended.empty() && !server.state().finished, "Local client timeout stopped hosting");
        if (Clock::now() - lastHeartbeat > std::chrono::milliseconds(100)) {
            Commands heartbeat; heartbeat.snapshotTick = guest.tick;
            heartbeat.missionAttempt = guest.snapshotState->missionAttempt;
            guest.network.send(guest.connection, heartbeat, false);
            lastHeartbeat = Clock::now();
        }
    };
    const auto check = [&] {
        pollGuest();
        if (guest.population != 2) return;
        if (freshJoin) {
            for (const auto& p : guest.snapshotState->players)
                if (p.id != guest.id && p.id != local && p.resolved) sawNewPlayer = true;
            return;
        }
        if (!local) for (const auto& p : guest.snapshotState->players) if (p.id != guest.id) local = p.id;
        const auto* host = playerState(guest, local);
        require(host != nullptr, "Host returned as another player");
        if (!stalled && host->resolved >= 12) {
            stalled = true;
            const auto tick = guest.tick;
            const auto until = Clock::now() + std::chrono::milliseconds(expire ? 41500 : 10600);
            while (Clock::now() < until) {
                pollGuest();
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            require(guest.tick > tick + 120 && guest.population == (expire ? 1u : 2u),
                    "Guest simulation stopped or reservation had the wrong lifetime");
        } else if (sawRecovery && host->resolved > 0) resumedInput = true;
    };
    const auto feedback = [&](const std::string& message) {
        if (message.find("Reconnecting") != std::string::npos) sawRecovery = true;
        return true;
    };
    runHostingClient([&] { require(runClientSession(client, nullptr, feedback, check) == 0, "Client session failed"); },
        [&](const std::string& reason) {
            require(expire && !freshJoin && reason.find("reservation is unavailable") != std::string::npos,
                    "Unexpected hosting-only transition: " + reason);
            require(!server.state().finished && guest.ended.empty() && guest.population == 1,
                    "Healthy guests were dropped when the host's reservation expired");
            freshJoin = true; client.seconds = .7;
            return true; // The host explicitly requests a fresh player.
        });
    require(stalled && sawRecovery && (expire ? sawNewPlayer : resumedInput),
            "The local client did not recover in the existing hosted world");
}
} // namespace

void testReconnection(const multiplayer::ServerOptions& options, const std::string& fingerprint, bool expire) {
    if (expire) { localClientTimeout(options, fingerprint, true); return; }
    reservationDeadline();
    hostClientError(options, fingerprint);
    retainedPlayer(options, fingerprint);
    localClientTimeout(options, fingerprint, false);
    std::cout << "Player reservation, expiry, inventory, position and automatic host recovery passed\n";
}
