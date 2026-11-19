#pragma once
#include "network.hpp"
#include "reconnection.hpp"

namespace multiplayer {
// One entry per authoritative player, including players between connections.
class PlayerSessions {
public:
    using Clock = std::chrono::steady_clock;
    ResumeToken join(std::uint32_t player, HSteamNetConnection connection);
    struct Binding { std::uint32_t player; HSteamNetConnection previous; };
    std::optional<Binding> resume(const Hello& hello, HSteamNetConnection connection, Clock::time_point now);
    void interrupt(std::uint32_t player, Clock::time_point now);
    void confirm(std::uint32_t player) { slots_.at(player).resumeDeadline.reset(); }
    void leave(std::uint32_t player) { slots_.erase(player); }
    std::vector<std::uint32_t> expired(Clock::time_point now) const;
private:
    struct Slot {
        ResumeToken token;
        HSteamNetConnection connection;
        std::uint32_t attempt = 0;
        std::optional<Clock::time_point> resumeDeadline{};
        Clock::time_point confirmationDeadline{};
    };
    std::map<std::uint32_t, Slot> slots_;
};
} // namespace multiplayer
