#include "network.hpp"
#include "diagnostics/report.hpp"
#include "ragdoll_pose_codec.hpp"
#include <steam/isteamnetworkingutils.h>
#include <stdexcept>
#include <algorithm>
#include <cstring>
#include <mutex>
#include <random>

namespace multiplayer {
namespace {
// GNS has one process-wide interface and callback queue. Serialize callback
// dispatch with endpoint access; a callback may belong to another session thread.
std::recursive_mutex runtimeMutex;
std::size_t runtimeUsers = 0;
float runtimeLag = 0, runtimeLoss = 0;
std::map<HSteamListenSocket, Network*> listeners;
std::map<HSteamNetConnection, Network*> owners;
}
Network::Network(float lag, float loss) {
    std::lock_guard<std::recursive_mutex> lock(runtimeMutex);
    // Packet simulation is a GNS global setting. Integrated server/client
    // endpoints use the same application options; never silently overwrite it.
    if (runtimeUsers && (lag != runtimeLag || loss != runtimeLoss))
        throw std::invalid_argument("Packet simulation settings must match within one process");
    if (!runtimeUsers) {
        SteamDatagramErrMsg error;
        if (!GameNetworkingSockets_Init(nullptr, error)) throw std::runtime_error(error);
    }
    sockets_ = SteamNetworkingSockets();
    group_ = sockets_->CreatePollGroup();
    if (group_ == k_HSteamNetPollGroup_Invalid) {
        if (!runtimeUsers) GameNetworkingSockets_Kill();
        throw std::runtime_error("Cannot create network poll group");
    }
    if (!runtimeUsers) {
        SteamNetworkingUtils()->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketLag_Send, lag);
        SteamNetworkingUtils()->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketLoss_Send, loss);
        runtimeLag = lag; runtimeLoss = loss;
    }
    ++runtimeUsers;
}
Network::~Network() {
    std::lock_guard<std::recursive_mutex> lock(runtimeMutex);
    for (const auto c : connections_) {
        owners.erase(c);
        sockets_->CloseConnection(c, 0, listener_ != k_HSteamListenSocket_Invalid ? "Host ended the session" : "Client disconnected", false);
    }
    if (listener_ != k_HSteamListenSocket_Invalid) {
        listeners.erase(listener_);
        sockets_->CloseListenSocket(listener_);
    }
    sockets_->DestroyPollGroup(group_);
    if (!--runtimeUsers) GameNetworkingSockets_Kill();
}
void Network::listen(std::uint16_t port, bool loopbackOnly, std::size_t capacity) {
    std::lock_guard<std::recursive_mutex> lock(runtimeMutex);
    if (listener_ != k_HSteamListenSocket_Invalid || !capacity || capacity > maxPlayers)
        throw std::invalid_argument("Invalid listener capacity or duplicate listen");
    capacity_ = capacity;
    SteamNetworkingIPAddr address; address.Clear(); address.m_port = port;
    if (loopbackOnly) address.SetIPv4(0x7f000001, port);
    SteamNetworkingConfigValue_t config;
    config.SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, reinterpret_cast<void*>(status));
    // This GNS version requires a nonzero listen port. For private sessions,
    // try random high ports and let the actual bind arbitrate availability.
    static std::mt19937 ports(std::random_device{}());
    std::uniform_int_distribution<unsigned int> highPort(49152, 65535);
    for (int attempt = 0; attempt < (port ? 1 : 32); ++attempt) {
        if (!port) address.m_port = static_cast<std::uint16_t>(highPort(ports));
        listener_ = sockets_->CreateListenSocketIP(address, 1, &config);
        if (listener_ != k_HSteamListenSocket_Invalid) break;
    }
    if (listener_ == k_HSteamListenSocket_Invalid) throw std::runtime_error("Cannot listen on UDP port (it may already be in use)");
    listeners.emplace(listener_, this);
}
std::uint16_t Network::listeningPort() const {
    std::lock_guard<std::recursive_mutex> lock(runtimeMutex);
    SteamNetworkingIPAddr address;
    if (!sockets_->GetListenSocketAddress(listener_, &address)) throw std::runtime_error("Cannot query server port");
    return address.m_port;
}
HSteamNetConnection Network::connect(const std::string& text) {
    std::lock_guard<std::recursive_mutex> lock(runtimeMutex);
    SteamNetworkingIPAddr address;
    if (!address.ParseString(text.c_str()) || !address.m_port) throw std::runtime_error("Use a numeric IP:port, e.g. 127.0.0.1:27020");
    SteamNetworkingConfigValue_t config;
    config.SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, reinterpret_cast<void*>(status));
    const auto c = sockets_->ConnectByIPAddress(address, 1, &config);
    if (c == k_HSteamNetConnection_Invalid) throw std::runtime_error("Cannot connect to server");
    connections_.insert(c);
    owners[c] = this;
    if (!configureLanes(c) || !sockets_->SetConnectionPollGroup(c, group_)) {
        close(c, "Cannot configure peer transport");
        throw std::runtime_error("Cannot configure peer transport");
    }
    return c;
}
void Network::status(SteamNetConnectionStatusChangedCallback_t* info) {
    const auto c = info->m_hConn;
    Network* owner = nullptr;
    if (const auto it = owners.find(c); it != owners.end()) owner = it->second;
    else if (const auto listener = listeners.find(info->m_info.m_hListenSocket); listener != listeners.end())
        owner = listener->second;
    if (!owner) return; // Late callback for an endpoint already destroyed.
    auto& self = *owner;
    if (info->m_info.m_eState == k_ESteamNetworkingConnectionState_Connecting && self.listener_ != k_HSteamListenSocket_Invalid) {
        // A returning player may still own a stale socket. Player admission is
        // checked after Hello; allow bounded room for replacement handshakes.
        if (self.connections_.size() >= self.capacity_ * 2 || self.sockets_->AcceptConnection(c) != k_EResultOK) {
            self.sockets_->CloseConnection(c, interruptedConnection, "Server busy accepting connections", false); return;
        }
        self.connections_.insert(c);
        owners[c] = &self;
        if (!self.configureLanes(c) || !self.sockets_->SetConnectionPollGroup(c, self.group_)) {
            self.close(c, "Cannot configure peer transport"); return;
        }
    }
    self.pendingEvents_.push_back({c, info->m_info.m_eState, info->m_info.m_szEndDebug, info->m_info.m_eEndReason});
}
std::vector<std::pair<HSteamNetConnection, Message>> Network::receive() {
    std::lock_guard<std::recursive_mutex> lock(runtimeMutex);
    sockets_->RunCallbacks();
    for (const auto c : connections_) pump(c);
    std::vector<std::pair<HSteamNetConnection, Message>> result;
    reportPackets.clear();
    // Bound receive work so a peer cannot indefinitely postpone simulation ticks.
    for (int i = 0; i < 128; ++i) {
        SteamNetworkingMessage_t* raw = nullptr;
        const int count = sockets_->ReceiveMessagesOnPollGroup(group_, &raw, 1);
        if (count < 0) throw std::runtime_error("Network receive failed");
        if (!count) break;
        const auto c = raw->m_conn;
        try {
            if (connections_.count(c) && raw->m_idxLane == 3) {
                if (raw->m_cbSize > 0 && raw->m_cbSize <= int(diagnostics::maxPacket))
                    reportPackets.emplace_back(c, std::string(static_cast<const char*>(raw->m_pData), raw->m_cbSize));
            } else if (connections_.count(c)) {
                auto message = decode(raw->m_pData, raw->m_cbSize);
                if (receiveMessage(c, message)) result.emplace_back(c, std::move(message));
            }
        }
        catch (const std::exception&) { close(c, "Malformed or incompatible message", malformedMessage); }
        raw->Release();
    }
    events.clear(); events.swap(pendingEvents_);
    return result;
}
bool Network::receiveMessage(HSteamNetConnection c, Message& message) {
    if (const auto* fragment = std::get_if<Fragment>(&message)) {
        const auto bytes = fragments_[c].add(*fragment);
        if (!bytes) return false;
        message = decode(bytes->data(), bytes->size());
        if (std::holds_alternative<Fragment>(message)) throw std::runtime_error("Nested fragments");
    }
    if (listener_ != k_HSteamListenSocket_Invalid) {
        if (std::holds_alternative<CompressedSnapshot>(message))
            throw std::runtime_error("Clients cannot send compressed world state");
        if (std::holds_alternative<SnapshotResync>(message)) {
            // Future updates stay independent until a new receipt arrives.
            snapshots_.erase(c);
            return false;
        }
        if (const auto* commands = std::get_if<Commands>(&message)) {
            const auto it = snapshots_.find(c);
            if (it != snapshots_.end())
                it->second.codec.acknowledge(commands->snapshotTick, commands->missionAttempt);
        }
    } else if (const auto* packet = std::get_if<CompressedSnapshot>(&message)) {
        auto& channel = snapshots_[c];
        auto snapshot = channel.codec.unpack(*packet);
        if (!snapshot) {
            // A reliable request clears the sender's entire history. Older
            // references cannot become current again on this connection.
            if (packet->referenceTick <= channel.resyncThrough || channel.codec.retired(packet->referenceTick))
                return false;
            if (channel.resyncPending || send(c, SnapshotResync{}, true)) {
                channel.resyncThrough = packet->referenceTick;
                channel.resyncPending = true;
            }
            return false;
        }
        if (!packet->referenceTick && snapshot->tick >= channel.resyncThrough)
            channel.resyncPending = false;
        message = std::move(*snapshot);
    } else if (std::holds_alternative<SnapshotResync>(message)) {
        throw std::runtime_error("Unexpected snapshot resync");
    }
    return true;
}
double Network::estimatedOneWaySeconds(HSteamNetConnection c) const {
    std::lock_guard<std::recursive_mutex> lock(runtimeMutex);
    if (!connections_.count(c)) return 0;
    SteamNetConnectionRealTimeStatus_t status{};
    if (sockets_->GetConnectionRealTimeStatus(c, &status, 0, nullptr) != k_EResultOK ||
        status.m_eState != k_ESteamNetworkingConnectionState_Connected || status.m_nPing <= 0)
        return 0;
    return std::min(.5, double(status.m_nPing) / 2000);
}
bool Network::sendPose(HSteamNetConnection c, const CorpsePose& pose, RagdollPosePackets& packets) {
    const auto& bytes = packets.packet(pose);
    std::lock_guard<std::recursive_mutex> lock(runtimeMutex);
    return connections_.count(c) && sendBulk(c, bytes);
}

bool Network::sendBulk(HSteamNetConnection c, const std::vector<std::uint8_t>& bytes) {
    SteamNetConnectionRealTimeStatus_t status{};
    SteamNetConnectionRealTimeLaneStatus_t lanes[2]{};
    if (sockets_->GetConnectionRealTimeStatus(c, &status, 2, lanes) != k_EResultOK ||
        lanes[1].m_cbPendingReliable + lanes[1].m_cbSentUnackedReliable + bytes.size() > 32 * 1024)
        return false;
    auto* packet = SteamNetworkingUtils()->AllocateMessage(static_cast<int>(bytes.size()));
    if (!packet) return false;
    std::memcpy(packet->m_pData, bytes.data(), bytes.size());
    packet->m_conn = c; packet->m_nFlags = k_nSteamNetworkingSend_Reliable; packet->m_idxLane = 1;
    int64 result = 0;
    sockets_->SendMessages(1, &packet, &result);
    return result > 0;
}

bool Network::send(HSteamNetConnection c, const Message& message, bool reliable) {
    std::lock_guard<std::recursive_mutex> lock(runtimeMutex);
    if (!connections_.count(c)) return false;
    if (std::holds_alternative<BirdFrame>(message) && !reliable)
        throw std::invalid_argument("Boid commands require ordered reliable delivery");
    const bool snapshot = !reliable && std::holds_alternative<Snapshot>(message);
    auto bytes = snapshot ? snapshots_[c].codec.pack(message) : encode(message);
    if (std::holds_alternative<VoicePacket>(message)) {
        if (reliable) throw std::invalid_argument("Voice requires unreliable delivery");
        SteamNetConnectionRealTimeStatus_t status{};
        SteamNetConnectionRealTimeLaneStatus_t lanes[3]{};
        if (sockets_->GetConnectionRealTimeStatus(c, &status, 3, lanes) != k_EResultOK ||
            lanes[2].m_cbPendingUnreliable > 2048) return false;
        auto* packet = SteamNetworkingUtils()->AllocateMessage(static_cast<int>(bytes.size()));
        if (!packet) return false;
        std::memcpy(packet->m_pData, bytes.data(), bytes.size());
        packet->m_conn = c; packet->m_idxLane = 2; packet->m_nFlags = k_nSteamNetworkingSend_UnreliableNoDelay;
        int64 result = 0; sockets_->SendMessages(1, &packet, &result);
        return result > 0;
    }
    if (std::holds_alternative<CorpsePose>(message) || std::holds_alternative<ZombieSetups>(message) ||
        std::holds_alternative<CharacterAppearanceChunk>(message) || std::holds_alternative<DogFrame>(message)) {
        if (!reliable) throw std::invalid_argument("Appearance, zombie setup and physics poses require reliable bulk delivery");
        return sendBulk(c, bytes);
    }
    if (!reliable && (bytes.size() > fragmentBytes || snapshot)) {
        outgoing_[c].enqueue(std::move(bytes)); pump(c); return true;
    }
    const auto result = sockets_->SendMessageToConnection(c, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
        reliable ? k_nSteamNetworkingSend_Reliable : k_nSteamNetworkingSend_UnreliableNoDelay, nullptr);
    if (result == k_EResultLimitExceeded && reliable) close(c, "Outgoing queue full", interruptedConnection);
    return result == k_EResultOK;
}
bool Network::configureLanes(HSteamNetConnection c) {
    // Reserve a share for bulk even when essential snapshots saturate the link.
    // Separate lanes also prevent reliable pose retransmits blocking movement.
    const int priorities[] = {0, 0, 0, 1};
    const uint16 weights[] = {4, 1, 2, 1};
    return sockets_->ConfigureConnectionLanes(c, 4, priorities, weights) == k_EResultOK;
}
std::string Network::failureStats(HSteamNetConnection c) const {
    std::lock_guard<std::recursive_mutex> lock(runtimeMutex);
    SteamNetConnectionRealTimeStatus_t s{};
    if (!connections_.count(c) || sockets_->GetConnectionRealTimeStatus(c, &s, 0, nullptr) != k_EResultOK)
        return " transport=unavailable";
    return " ping_ms=" + std::to_string(s.m_nPing) + " pending_bytes=" +
        std::to_string(s.m_cbPendingReliable + s.m_cbPendingUnreliable) +
        " unacked_bytes=" + std::to_string(s.m_cbSentUnackedReliable);
}
bool Network::sendReport(HSteamNetConnection c, std::string_view bytes) {
    std::lock_guard<std::recursive_mutex> lock(runtimeMutex);
    SteamNetConnectionRealTimeStatus_t status{};
    SteamNetConnectionRealTimeLaneStatus_t lanes[4]{};
    if (bytes.empty() || bytes.size() > diagnostics::maxPacket || !connections_.count(c) ||
        sockets_->GetConnectionRealTimeStatus(c, &status, 4, lanes) != k_EResultOK ||
        status.m_eState != k_ESteamNetworkingConnectionState_Connected ||
        status.m_cbPendingReliable + status.m_cbPendingUnreliable > 16384 ||
        lanes[3].m_cbSentUnackedReliable > 32768) return false;
    auto* packet = SteamNetworkingUtils()->AllocateMessage(int(bytes.size()));
    if (!packet) return false;
    std::memcpy(packet->m_pData, bytes.data(), bytes.size());
    packet->m_conn = c;
    packet->m_idxLane = 3;
    packet->m_nFlags = k_nSteamNetworkingSend_ReliableNoNagle;
    int64 result = 0;
    sockets_->SendMessages(1, &packet, &result);
    return result > 0;
}
void Network::pump(HSteamNetConnection c) {
    const auto queued = outgoing_.find(c);
    if (queued == outgoing_.end() || queued->second.empty()) return;
    SteamNetConnectionRealTimeStatus_t status{};
    SteamNetConnectionRealTimeLaneStatus_t lanes[2]{};
    if (sockets_->GetConnectionRealTimeStatus(c, &status, 2, lanes) != k_EResultOK ||
        status.m_eState != k_ESteamNetworkingConnectionState_Connected) return;
    // Bound the essential lane to roughly 10 ms of transport capacity. Query
    // before each pump so repeated calls in one simulation tick cannot burst.
    const int window = std::clamp(status.m_nSendRateBytesPerSecond / 100, 1200, 16 * 1024);
    const int available = window - lanes[0].m_cbPendingUnreliable - lanes[0].m_cbPendingReliable;
    if (available <= 0) return;
    queued->second.pump(static_cast<std::size_t>(available), [&](const auto& packet) {
        return sockets_->SendMessageToConnection(c, packet.data(), static_cast<std::uint32_t>(packet.size()),
            k_nSteamNetworkingSend_UnreliableNoDelay, nullptr) == k_EResultOK;
    });
}
void Network::close(HSteamNetConnection c, const std::string& reason, int endReason) {
    std::lock_guard<std::recursive_mutex> lock(runtimeMutex);
    if (connections_.erase(c)) {
        owners.erase(c);
        fragments_.erase(c);
        outgoing_.erase(c);
        snapshots_.erase(c);
        sockets_->CloseConnection(c, endReason, reason.c_str(), false);
        pendingEvents_.push_back({c, k_ESteamNetworkingConnectionState_ProblemDetectedLocally, reason, endReason});
    }
}
} // namespace multiplayer
