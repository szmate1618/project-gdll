#pragma once
#include "voice_packet.hpp"
#include <optional>

namespace multiplayer {
// One per authenticated connection. Wall time, independent of simulation/sleep.
class VoiceRelay {
public:
    std::optional<VoicePacket> accept(std::uint32_t player, const VoicePacket& packet, double now);
private:
    double last_ = -1, tokens_ = 8;
};
}
