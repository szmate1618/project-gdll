#include "connection.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

namespace multiplayer {
ClientConnection::ClientConnection(Network& network, std::string address, Hello hello)
    : network_(network), address_(std::move(address)), hello_(std::move(hello)), handle_(network.connect(address_)) {}

std::string ClientConnection::progress(double now) const {
    return "Reconnecting to your player (" + std::to_string(static_cast<int>(std::ceil(std::max(0., *deadline_ - now)))) + " s remaining)";
}
void ClientConnection::interrupt(const std::string& reason, double now) {
    if (!player_ || hello_.token == ResumeToken{}) throw ConnectionLost(reason);
    if (!deadline_) {
        deadline_ = now + reconnectWindow.count();
        delay_ = 0;
        std::cerr << reason << ". Reconnecting for " << reconnectWindow.count() << " seconds." << std::endl;
    }
    if (handle_ != k_HSteamNetConnection_Invalid) network_.close(handle_, reason, interruptedConnection);
    handle_ = k_HSteamNetConnection_Invalid;
    welcomed_ = false;
    nextAttempt_ = now + std::min(delay_, std::max(.25, (*deadline_ - now) / 2));
    delay_ = std::min(4., std::max(1., delay_ * 2));
}
void ClientConnection::update(double now) {
    if (!deadline_) return;
    if (now >= *deadline_) throw ConnectionLost("Connection lost: server stopped responding (30-second reconnect window expired)");
    if (handle_ != k_HSteamNetConnection_Invalid && now >= attemptDeadline_)
        interrupt("Reconnect attempt timed out", now);
    if (handle_ != k_HSteamNetConnection_Invalid || now < nextAttempt_) return;
    ++hello_.attempt;
    try { handle_ = network_.connect(address_); }
    catch (const std::runtime_error& error) { interrupt(error.what(), now); return; }
    attemptDeadline_ = now + 5;
    if (attemptDeadline_ + delay_ >= *deadline_) attemptDeadline_ = *deadline_;
}
void ClientConnection::event(const Network::Event& event, double now) {
    if (event.connection != handle_) return;
    if (event.state == k_ESteamNetworkingConnectionState_Connected) {
        if (!network_.send(handle_, hello_, true)) interrupt("Cannot send handshake", now);
    } else if (event.state == k_ESteamNetworkingConnectionState_ClosedByPeer ||
               event.state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally) {
        const auto reason = "Connection ended: " + event.reason;
        if (canReconnect(event.endReason)) interrupt(reason, now);
        else if (recovering() || event.endReason == resumeUnavailable) throw ConnectionLost(reason);
        else throw std::runtime_error(reason);
    }
}
void ClientConnection::accept(const Welcome& welcome) {
    if (welcomed_ || (player_ && (welcome.player != player_ || hello_.token != welcome.token)))
        throw std::runtime_error("Unexpected player reconnect identity");
    player_ = welcome.player;
    hello_.token = welcome.token;
    welcomed_ = true;
}
} // namespace multiplayer
