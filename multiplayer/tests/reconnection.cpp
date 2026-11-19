#include "session_peer.hpp"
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
    require(slots.expired(start + seconds(29)).empty(), "Lost slot expired early");
    require(slots.resume(hello, 12, start + seconds(29)).has_value(), "Last-second resume failed");
    require(!slots.resume(hello, 13, start + seconds(29)), "Late handshake replaced a newer socket");
    slots.interrupt(1, start + seconds(29));
    ++hello.attempt;
    require(slots.expired(start + seconds(30)) == std::vector<std::uint32_t>{1} &&
            !slots.resume(hello, 14, start + seconds(30)), "Unconfirmed retries extended the reservation");
}

const PlayerState* playerState(const Peer& peer, std::uint32_t id) {
    if (peer.snapshotState)
        for (const auto& player : peer.snapshotState->players) if (player.id == id) return &player;
    return nullptr;
}
void retainedPlayer(const ServerOptions& options, const std::string& fingerprint) {
    LocalServer server(options, {true, 1});
    const auto port = ready(server);
    Peer player(port, fingerprint);
    waitFor([&] { player.poll(); return player.id && playerState(player, player.id); }, "Player never spawned");
    const auto origin = playerState(player, player.id)->movement.feet;
    for (unsigned batch = 0; batch < 4; ++batch) {
        Commands inputs;
        for (unsigned i = 0; i < 30; ++i) {
            auto& c = inputs.commands.emplace_back();
            c.sequence = batch * 30 + i + 1;
            c.movement.forward = batch == 3 ? 0 : 1;
            c.flashlight = false;
            if (c.sequence == 1) {
                using Action = viewer::InventoryDragActionKind;
                c.inventoryActions = {{Action::PickUp, "pistol_rounds_1", ""}, {Action::DropGround, "pistol_rounds_1", ""}};
            }
        }
        require(player.network.send(player.connection, inputs, true), "Could not move player or drop inventory");
    }
    waitFor([&] { player.poll(); return playerState(player, player.id)->resolved == 120; }, "Player inputs were not resolved");
    const auto before = *playerState(player, player.id);
    require(glm::distance(origin, before.movement.feet) > .5f, "Player did not move away from spawn");
    require(before.inventoryState &&
        std::none_of(before.inventoryState->items.begin(), before.inventoryState->items.end(),
            [](const auto& item) { return item.id == "pistol_rounds_1"; }), "Player did not drop the ammunition stack");
    player.network.close(player.connection, "Lost link", interruptedConnection);
    Peer other(port, fingerprint);
    waitFor([&] { other.poll(); return !other.ended.empty(); }, "Unrelated join took the reserved slot");
    require(other.ended == "Server full", "Unexpected reserved-slot rejection");
    Peer resumed(port, fingerprint, false, player.token, 1);
    waitFor([&] { resumed.poll(); return resumed.id && playerState(resumed, resumed.id); }, "Returning player never received state");
    const auto& after = *playerState(resumed, resumed.id);
    require(resumed.id == player.id && resumed.population == 1 && glm::distance(after.movement.feet, before.movement.feet) < .03f,
            "Reconnection spawned a duplicate or moved the player");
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
    resumed.network.send(resumed.connection, Commands{{command}}, true);
    waitFor([&] { resumed.poll(); return playerState(resumed, resumed.id)->resolved == 1; }, "Resumed input was not acknowledged");
    // One-way loss can leave the old socket connected even in a full lobby.
    Peer replacement(port, fingerprint, false, player.token, 2);
    waitFor([&] { resumed.poll(); replacement.poll(); return replacement.id && !resumed.ended.empty(); }, "Stale socket blocked resume");
    require(replacement.id == player.id && resumed.ended == "Connection replaced", "Old socket retained ownership");
    replacement.network.send(replacement.connection, Goodbye{}, true);
    waitFor([&] { replacement.poll(); return !replacement.ended.empty(); }, "Explicit leave failed");
    Peer departed(port, fingerprint, false, player.token, 3);
    waitFor([&] { departed.poll(); return !departed.ended.empty(); }, "Explicit leave retained a resume token");
    require(!departed.id && departed.ended.find("unavailable") != std::string::npos, "Departed player was silently respawned");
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
    retainedPlayer(options, fingerprint);
    localClientTimeout(options, fingerprint, false);
    std::cout << "Player reservation, expiry, inventory, position and automatic host recovery passed\n";
}
