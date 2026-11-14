#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace multiplayer {
// One 20 ms mono Opus frame. No positions: session voice is non-positional.
constexpr int voiceSampleRate = 24000, voiceFrameSamples = 480;
constexpr std::size_t maxVoicePacketBytes = 240;
struct VoicePacket {
    std::uint32_t player = 0; // Clients send zero; the server supplies the authenticated ID.
    std::uint32_t sequence = 0; // Counts transmitted frames, wraps modulo 2^32.
    std::vector<std::uint8_t> opus;
    std::uint32_t generation = 0; // New talk spurt/capture restart; reject delayed older spurts.
};
struct VoiceParticipant { std::uint32_t player = 0; std::string name; };
struct VoiceRoster { std::vector<VoiceParticipant> players; }; // Reliable, only when membership changes.
}
