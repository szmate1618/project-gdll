#pragma once
#include "voice_packet.hpp"
#include "voice_settings.hpp"
#include <array>
#include <deque>
#include <memory>
#include <optional>

namespace multiplayer {
using VoicePcm = std::array<std::int16_t, voiceFrameSamples>;
class VoiceEncoder {
public:
    VoiceEncoder();
    ~VoiceEncoder();
    VoiceEncoder(const VoiceEncoder&) = delete;
    VoiceEncoder& operator=(const VoiceEncoder&) = delete;
    // Exactly one 20 ms capture block; gating includes 60 ms of pre-roll.
    std::vector<VoicePacket> process(const VoicePcm& samples, const viewer::VoiceSettings& settings, bool talkHeld);
    void reset(); // Drop pre-roll and gate state on mute, focus loss, or a capture stall.
    float levelDb() const { return levelDb_; }
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::deque<VoicePcm> preRoll_;
    std::uint32_t sequence_ = 0;
    std::uint32_t generation_ = 0;
    int remainingFrames_ = 0;
    float levelDb_ = -96;
    bool active_ = false;
};
class VoiceDecoder {
public:
    VoiceDecoder();
    ~VoiceDecoder();
    VoiceDecoder(const VoiceDecoder&) = delete;
    VoiceDecoder& operator=(const VoiceDecoder&) = delete;
    bool receive(const VoicePacket& packet, double now);
    // At most one 20 ms block; bounded 60 ms jitter buffer and brief loss concealment.
    std::optional<VoicePcm> pull(double now);
    void reset();
    std::size_t queued() const { return packets_.size(); }
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::deque<VoicePacket> packets_;
    std::uint32_t expected_ = 0;
    std::optional<std::uint32_t> generation_;
    double next_ = 0, lastReceive_ = -1;
    int missing_ = 0;
    bool active_ = false, started_ = false;
};
}
