#include "voice_relay.hpp"
#include <algorithm>
#include <cmath>

namespace multiplayer {
std::optional<VoicePacket> VoiceRelay::accept(std::uint32_t player, const VoicePacket& packet, double now) {
    if (!player || packet.player || packet.opus.empty() || packet.opus.size() > maxVoicePacketBytes || !std::isfinite(now)) return {};
    if (last_ >= 0) tokens_ = std::min(8., tokens_ + std::max(0., now - last_) * 55);
    last_ = now;
    if (tokens_ < 1) return {};
    --tokens_;
    auto result = packet;
    result.player = player;
    return result;
}
}
