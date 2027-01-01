#pragma once
#include "voice_packet.hpp"
#include "voice_settings.hpp"
#include <memory>
#include <vector>

namespace multiplayer {
// Window-thread ownership. Borrows the existing current OpenAL playback context;
// destroy before ClientAudio. Capture failure leaves incoming voice operational.
class ClientVoice {
public:
    explicit ClientVoice(bool playbackEnabled);
    ~ClientVoice();
    ClientVoice(const ClientVoice&) = delete;
    ClientVoice& operator=(const ClientVoice&) = delete;
    void action(viewer::VoiceAction action);
    void suspend(); // Discard buffered speech before the output device resumes.
    void receive(const VoicePacket& packet, double now);
    std::vector<VoicePacket> update(const viewer::VoiceSettings& settings, double now,
        bool connected, bool focused, bool talkHeld, bool testMicrophone);
    viewer::VoiceStatus status() const;
    std::vector<std::uint32_t> speakers(double now) const;
    void retainPlayers(const std::vector<std::uint32_t>& players);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
