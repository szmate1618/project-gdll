#include "player_sessions.hpp"
#include <openssl/rand.h>
#include <algorithm>
#include <stdexcept>

namespace multiplayer {
ResumeToken PlayerSessions::join(std::uint32_t player, HSteamNetConnection connection) {
    ResumeToken token;
    do {
        if (RAND_bytes(token.data(), static_cast<int>(token.size())) != 1)
            throw std::runtime_error("Could not create a player reconnect token");
    } while (token == ResumeToken{} || std::any_of(slots_.begin(), slots_.end(),
        [&](const auto& item) { return item.second.token == token; }));
    slots_.emplace(player, Slot{token, connection});
    return token;
}
std::optional<PlayerSessions::Binding> PlayerSessions::resume(const Hello& hello, HSteamNetConnection connection, Clock::time_point now) {
    for (auto& [id, slot] : slots_) {
        if (slot.token != hello.token) continue;
        if (hello.attempt <= slot.attempt || (slot.resumeDeadline && now >= *slot.resumeDeadline)) return {};
        if (!slot.resumeDeadline) slot.resumeDeadline = now + reconnectWindow;
        const Binding binding{id, slot.connection};
        slot.connection = connection;
        slot.attempt = hello.attempt;
        slot.confirmationDeadline = now + reconnectHandshakeTimeout;
        return binding;
    }
    return {};
}
void PlayerSessions::interrupt(std::uint32_t player, Clock::time_point now) {
    auto& slot = slots_.at(player);
    slot.connection = k_HSteamNetConnection_Invalid;
    if (!slot.resumeDeadline) slot.resumeDeadline = now + reconnectWindow;
}
std::vector<std::uint32_t> PlayerSessions::expired(Clock::time_point now) const {
    std::vector<std::uint32_t> result;
    for (const auto& [id, slot] : slots_) {
        if (!slot.resumeDeadline || now < *slot.resumeDeadline) continue;
        // Only the already accepted socket can still confirm this player.
        if (slot.connection == k_HSteamNetConnection_Invalid || now >= slot.confirmationDeadline)
            result.push_back(id);
    }
    return result;
}
} // namespace multiplayer
