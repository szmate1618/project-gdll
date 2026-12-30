#pragma once
#include "protocol.hpp"
#include "fragments.hpp"
#include "outgoing_snapshots.hpp"
#include "snapshot_compression.hpp"
#include <steam/steamnetworkingsockets.h>
#include <set>
#include <string_view>
#include <utility>

namespace multiplayer {
class RagdollPosePackets;
// GameNetworkingSockets reserves 1000–1999 for application end reasons.
constexpr int interruptedConnection = k_ESteamNetConnectionEnd_App_Min + 1;
constexpr int resumeUnavailable = k_ESteamNetConnectionEnd_App_Min + 2;
constexpr int outgoingSizeLimit = k_ESteamNetConnectionEnd_App_Min + 3;
constexpr int malformedMessage = k_ESteamNetConnectionEnd_App_Min + 4;
constexpr int campaignSaved = k_ESteamNetConnectionEnd_App_Min + 5;
inline bool canReconnect(int reason) {
    return reason == interruptedConnection || reason == k_ESteamNetConnectionEnd_Remote_Timeout ||
        reason == k_ESteamNetConnectionEnd_Misc_Timeout || reason == k_ESteamNetConnectionEnd_Misc_PeerSentNoConnection ||
        reason == k_ESteamNetConnectionEnd_Local_OfflineMode || reason == k_ESteamNetConnectionEnd_Local_NetworkConfig;
}
class Network {
public:
    struct Event { HSteamNetConnection connection; ESteamNetworkingConnectionState state; std::string reason; int endReason = 0; };
    explicit Network(float fakeLagMs = 0, float fakeLossPercent = 0);
    ~Network();
    Network(const Network&) = delete;
    Network& operator=(const Network&) = delete;
    void listen(std::uint16_t port, bool loopbackOnly = false, std::size_t capacity = maxPlayers);
    std::uint16_t listeningPort() const;
    HSteamNetConnection connect(const std::string& address);
    std::vector<std::pair<HSteamNetConnection, Message>> receive();
    // Half the transport's smoothed RTT, in seconds, capped at 0.5; unavailable
    // measurements return zero. Asymmetric links need not match this estimate.
    double estimatedOneWaySeconds(HSteamNetConnection connection) const;
    std::vector<Event> events;
    // Out-of-band from the gameplay codec. Valid until the next receive().
    std::vector<std::pair<HSteamNetConnection, std::string>> reportPackets;
    bool sendReport(HSteamNetConnection connection, std::string_view packet);
    std::string failureStats(HSteamNetConnection connection) const;
    // Unreliable large messages are accepted into a bounded, replaceable queue.
    // CorpsePose, zombie setups and character appearances require reliable bulk delivery.
    // BirdFrame must be reliable: its watermark completes an ordered tick range.
    bool send(HSteamNetConnection connection, const Message& message, bool reliable);
    bool sendPose(HSteamNetConnection connection, const CorpsePose& pose, RagdollPosePackets& packets);
    void close(HSteamNetConnection connection, const std::string& reason, int endReason = k_ESteamNetConnectionEnd_App_Generic);
private:
    bool sendBulk(HSteamNetConnection connection, const std::vector<std::uint8_t>& bytes);
    static void status(SteamNetConnectionStatusChangedCallback_t* info);
    bool configureLanes(HSteamNetConnection connection);
    bool receiveMessage(HSteamNetConnection connection, Message& message);
    void pump(HSteamNetConnection connection);
    ISteamNetworkingSockets* sockets_ = nullptr;
    HSteamListenSocket listener_ = k_HSteamListenSocket_Invalid;
    HSteamNetPollGroup group_ = k_HSteamNetPollGroup_Invalid;
    std::set<HSteamNetConnection> connections_;
    std::vector<Event> pendingEvents_;
    std::map<HSteamNetConnection, Fragments> fragments_;
    std::map<HSteamNetConnection, OutgoingSnapshots> outgoing_;
    struct SnapshotChannel {
        SnapshotCompression codec;
        std::uint64_t resyncThrough = 0; // Newest missing tick covered by an accepted request.
        bool resyncPending = false;
    };
    std::map<HSteamNetConnection, SnapshotChannel> snapshots_;
    std::size_t capacity_ = maxPlayers;
};
} // namespace multiplayer
