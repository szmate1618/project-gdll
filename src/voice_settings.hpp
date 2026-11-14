#pragma once

namespace viewer {
enum class VoiceMode { PushToTalk, Activation, Disabled };
struct VoiceSettings {
    VoiceMode mode = VoiceMode::PushToTalk;
    float volume = 1; // Incoming voice gain, in addition to game master volume.
    float microphoneGain = 1; // Linear gain applied before activation and encoding.
    float thresholdDb = -40; // RMS dBFS after microphone gain; digital silence is -96.
    int releaseMs = 200; // Continue transmitting through brief pauses in speech.
};
inline bool operator==(const VoiceSettings& a, const VoiceSettings& b) {
    return a.mode == b.mode && a.volume == b.volume && a.microphoneGain == b.microphoneGain &&
        a.thresholdDb == b.thresholdDb && a.releaseMs == b.releaseMs;
}
inline bool operator!=(const VoiceSettings& a, const VoiceSettings& b) { return !(a == b); }
// Local UI snapshot. No ownership of devices, codecs, or network connections.
struct VoiceStatus {
    bool available = false, muted = false, deafened = false, transmitting = false;
    float levelDb = -96;
    const char* microphone = "Join multiplayer to use voice chat";
};
enum class VoiceAction { ToggleMute, ToggleDeafen };
}
