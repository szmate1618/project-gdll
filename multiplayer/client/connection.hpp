#pragma once
#include "network.hpp"
#include "reconnection.hpp"

namespace multiplayer {
// Owns the gameplay handshake and replacement sockets for one loaded scene.
// Times are monotonic seconds since the start of the client session.
class ClientConnection {
public:
    ClientConnection(Network& network, std::string address, Hello hello);
    HSteamNetConnection handle() const { return handle_; }
    bool welcomed() const { return welcomed_; }
    bool recovering() const { return deadline_.has_value(); }
    std::string progress(double now) const;
    void update(double now);
    void event(const Network::Event& event, double now);
    void accept(const Welcome& welcome);
    void receivedPlayerState() { deadline_.reset(); }
    void interrupt(const std::string& reason, double now);
private:
    Network& network_;
    std::string address_;
    Hello hello_;
    HSteamNetConnection handle_;
    std::uint32_t player_ = 0;
    bool welcomed_ = false;
    std::optional<double> deadline_;
    double nextAttempt_ = 0, attemptDeadline_ = 0, delay_ = 0;
};
} // namespace multiplayer
