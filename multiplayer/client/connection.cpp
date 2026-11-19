#include "connection.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

namespace multiplayer {
ClientConnection::ClientConnection(Network& network, std::string address, Hello hello)
    : network_(network), address_(std::move(address)), hello_(std::move(hello)), handle_(network.connect(address_)) {}

std::string ClientConnection::progress(double now) const {
    const bool finishing = welcomed_ || now >= *retryDeadline_;
    const double remaining = (finishing ? attemptDeadline_ : *retryDeadline_) - now;
    return (finishing ? "Finishing reconnect (" : "Reconnecting to your player (") +
        std::to_string(static_cast<int>(std::ceil(std::max(0., remaining)))) + " s remaining)";
}
void ClientConnection::interrupt(const std::string& reason, double now) {
    if (!player_ || hello_.token == ResumeToken{}) throw ConnectionLost(reason);
    if (!retryDeadline_) {
        retryDeadline_ = now + reconnectWindow.count();
        delay_ = 0;
        std::cerr << reason << ". Reconnecting for " << reconnectWindow.count() << " seconds." << std::endl;
    }
    if (handle_ != k_HSteamNetConnection_Invalid) network_.close(handle_, reason, interruptedConnection);
    handle_ = k_HSteamNetConnection_Invalid;
    welcomed_ = false;
    nextAttempt_ = now + std::min(delay_, std::max(.25, (*retryDeadline_ - now) / 2));
    delay_ = std::min(4., std::max(1., delay_ * 2));
}
void ClientConnection::update(double now) {
    if (!retryDeadline_) return;
    if (handle_ != k_HSteamNetConnection_Invalid && now < attemptDeadline_) return;
    if (now >= *retryDeadline_) throw ConnectionLost("Connection lost: server stopped responding (30-second reconnect window expired)");
    if (handle_ != k_HSteamNetConnection_Invalid)
        interrupt("Reconnect attempt timed out", now);
    if (now < nextAttempt_) return;
    ++hello_.attempt;
    try { handle_ = network_.connect(address_); }
    catch (const std::runtime_error& error) { interrupt(error.what(), now); return; }
    attemptDeadline_ = now + reconnectHandshakeTimeout.count();
    if (attemptDeadline_ + delay_ >= *retryDeadline_) attemptDeadline_ = *retryDeadline_;
}
void ClientConnection::event(const Network::Event& event, double now) {
    if (event.connection != handle_) return;
    if (event.state == k_ESteamNetworkingConnectionState_Connected) {
        if (retryDeadline_ && now >= *retryDeadline_) return;
        if (!network_.send(handle_, hello_, true)) { interrupt("Cannot send handshake", now); return; }
        if (retryDeadline_) {
            attemptDeadline_ = std::max(attemptDeadline_, now + reconnectHandshakeTimeout.count());
            // The final request may have been accepted before the cutoff even if its Welcome is delayed.
            if (attemptDeadline_ >= *retryDeadline_)
                attemptDeadline_ = *retryDeadline_ + reconnectHandshakeTimeout.count();
        }
    } else if (event.state == k_ESteamNetworkingConnectionState_ClosedByPeer ||
               event.state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally) {
        const auto reason = "Connection ended: " + event.reason;
        if (canReconnect(event.endReason)) interrupt(reason, now);
        else if (recovering() || event.endReason == resumeUnavailable || event.endReason == outgoingSizeLimit)
            throw ConnectionLost(reason);
        else throw std::runtime_error(reason);
    }
}
void ClientConnection::accept(const Welcome& welcome, double now) {
    if (welcomed_ || (player_ && (welcome.player != player_ || hello_.token != welcome.token)))
        throw std::runtime_error("Unexpected player reconnect identity");
    player_ = welcome.player;
    hello_.token = welcome.token;
    welcomed_ = true;
    if (retryDeadline_)
        attemptDeadline_ = std::min(now, *retryDeadline_) + reconnectHandshakeTimeout.count();
}
} // namespace multiplayer
