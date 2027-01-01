#include "voice.hpp"
#include "voice_codec.hpp"
#include <AL/al.h>
#include <AL/alc.h>
#include <algorithm>
#include <array>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>

namespace multiplayer {
namespace {
constexpr std::size_t playbackBuffers = 6, maxSpeakers = 7;
struct Speaker {
    VoiceDecoder decoder;
    ALuint source = 0;
    std::array<ALuint, playbackBuffers> buffers{};
    std::vector<ALuint> free;
    double lastPacket = -1;
    Speaker() {
        alGenSources(1, &source); alGenBuffers(static_cast<ALsizei>(buffers.size()), buffers.data());
        alSourcei(source, AL_SOURCE_RELATIVE, AL_TRUE);
        alSourcef(source, AL_ROLLOFF_FACTOR, 0); alSource3f(source, AL_POSITION, 0, 0, 0);
        free.assign(buffers.begin(), buffers.end());
    }
    ~Speaker() {
        if (source) { alSourceStop(source); alDeleteSources(1, &source); }
        alDeleteBuffers(static_cast<ALsizei>(buffers.size()), buffers.data());
    }
    void update(double now, float gain) {
        alSourcef(source, AL_GAIN, gain);
        ALint processed = 0; alGetSourcei(source, AL_BUFFERS_PROCESSED, &processed);
        while (processed-- > 0) {
            ALuint buffer = 0; alSourceUnqueueBuffers(source, 1, &buffer); free.push_back(buffer);
        }
        // Each decoder advances at 50 Hz. Limit queued audio and per-frame work.
        for (std::size_t i = 0; i < playbackBuffers && !free.empty(); ++i) {
            const auto pcm = decoder.pull(now);
            if (!pcm) break;
            const auto buffer = free.back(); free.pop_back();
            alBufferData(buffer, AL_FORMAT_MONO16, pcm->data(), static_cast<ALsizei>(pcm->size() * sizeof(std::int16_t)), voiceSampleRate);
            alSourceQueueBuffers(source, 1, &buffer);
        }
        ALint state = 0; alGetSourcei(source, AL_SOURCE_STATE, &state);
        if (free.size() < playbackBuffers && state != AL_PLAYING) alSourcePlay(source);
    }
};
}
struct ClientVoice::Impl {
    bool enabled = false, muted = false, deafened = false, captureFailed = false;
    bool capturing = false;
    bool testing = false;
    ALCdevice* capture = nullptr;
    VoiceEncoder encoder;
    std::map<std::uint32_t, std::unique_ptr<Speaker>> speakers;
    viewer::VoiceStatus status;
    viewer::VoiceMode mode = viewer::VoiceMode::Disabled;
    double nextCaptureAttempt = 0, lastTransmit = -1;
    explicit Impl(bool playback) : enabled(playback && alcGetCurrentContext()) {}
    ~Impl() { stopCapture(); if (capture) alcCaptureCloseDevice(capture); }
    void stopCapture() {
        if (capture) {
            if (capturing) alcCaptureStop(capture);
            ALCint samples = 0; alcGetIntegerv(capture, ALC_CAPTURE_SAMPLES, 1, &samples);
            if (samples > 0) {
                std::vector<std::int16_t> discard(static_cast<std::size_t>(samples));
                alcCaptureSamples(capture, discard.data(), samples);
            }
        }
        capturing = false; encoder.reset(); lastTransmit = -1;
    }
};
ClientVoice::ClientVoice(bool enabled) : impl_(std::make_unique<Impl>(enabled)) {}
ClientVoice::~ClientVoice() = default;
void ClientVoice::suspend() {
    if (impl_->capturing) impl_->stopCapture();
    impl_->speakers.clear();
}
void ClientVoice::action(viewer::VoiceAction action) {
    auto& v = *impl_;
    if (action == viewer::VoiceAction::ToggleMute) v.muted = !v.muted;
    else { v.deafened = !v.deafened; v.speakers.clear(); }
    // Deafen also blocks outgoing voice, preserving the previous explicit mute.
    v.stopCapture();
}
void ClientVoice::receive(const VoicePacket& packet, double now) {
    auto& v = *impl_;
    if (!v.enabled || v.deafened || v.mode == viewer::VoiceMode::Disabled || !packet.player) return;
    auto found = v.speakers.find(packet.player);
    if (found == v.speakers.end()) {
        if (v.speakers.size() >= maxSpeakers) return;
        found = v.speakers.emplace(packet.player, std::make_unique<Speaker>()).first;
    }
    if (found->second->decoder.receive(packet, now)) found->second->lastPacket = now;
}
std::vector<VoicePacket> ClientVoice::update(const viewer::VoiceSettings& settings, double now,
    bool connected, bool focused, bool talkHeld, bool testMicrophone) {
    auto& v = *impl_;
    if (settings.mode != v.mode) { v.stopCapture(); v.speakers.clear(); v.mode = settings.mode; }
    if (testMicrophone != v.testing) { v.stopCapture(); v.testing = testMicrophone; }
    if (v.enabled) {
        for (auto it = v.speakers.begin(); it != v.speakers.end();) {
            if (now - it->second->lastPacket > 2) it = v.speakers.erase(it);
            else { it->second->update(now, settings.volume); ++it; }
        }
    }
    std::vector<VoicePacket> result;
    const bool wantCapture = v.enabled && connected && focused &&
        (testMicrophone || (!v.muted && !v.deafened &&
            (settings.mode == viewer::VoiceMode::Activation || (settings.mode == viewer::VoiceMode::PushToTalk && talkHeld))));
    if (!wantCapture) {
        if (v.capturing) v.stopCapture();
    } else {
        if (!v.capture && now >= v.nextCaptureAttempt) {
            v.capture = alcCaptureOpenDevice(nullptr, voiceSampleRate, AL_FORMAT_MONO16, voiceSampleRate / 5);
            v.captureFailed = !v.capture;
            v.nextCaptureAttempt = v.capture ? 0 : now + 5;
            if (!v.capture) std::cerr << "Voice chat: cannot open default microphone; receiving voice remains available\n";
        }
        if (v.capture) {
            if (!v.capturing) { alcCaptureStart(v.capture); v.capturing = true; }
            ALCint samples = 0; alcGetIntegerv(v.capture, ALC_CAPTURE_SAMPLES, 1, &samples);
            // Discard a backlog after a stall rather than sending stale microphone audio.
            if (samples > voiceFrameSamples * 6) {
                std::vector<std::int16_t> discard(static_cast<std::size_t>(samples));
                alcCaptureSamples(v.capture, discard.data(), samples); v.encoder.reset();
            } else {
                for (int i = 0; i < samples / voiceFrameSamples; ++i) {
                    VoicePcm pcm{}; alcCaptureSamples(v.capture, pcm.data(), voiceFrameSamples);
                    auto effective = settings;
                    if (testMicrophone) effective.mode = viewer::VoiceMode::Disabled;
                    auto packets = v.encoder.process(pcm, effective, talkHeld);
                    result.insert(result.end(), std::make_move_iterator(packets.begin()), std::make_move_iterator(packets.end()));
                }
            }
            if (alcGetError(v.capture) != ALC_NO_ERROR) {
                v.stopCapture(); alcCaptureCloseDevice(v.capture); v.capture = nullptr;
                v.captureFailed = true; v.nextCaptureAttempt = now + 5; result.clear();
            }
        }
    }
    if (!result.empty()) v.lastTransmit = now;
    const char* message = !v.enabled ? "Audio disabled" : wantCapture && v.captureFailed ? "Microphone unavailable (retrying)" :
        !focused ? "Microphone paused while unfocused" : testMicrophone ? "Microphone test (not transmitted)" :
        v.deafened ? "Deafened (microphone also muted)" : v.muted ? "Microphone muted" :
        settings.mode == viewer::VoiceMode::Disabled ? "Voice chat off" :
        settings.mode == viewer::VoiceMode::PushToTalk ? "Hold V or Mouse 4 to talk" : "Voice activation enabled";
    v.status = {v.enabled, v.muted || v.deafened || settings.mode == viewer::VoiceMode::Disabled,
        v.deafened || settings.mode == viewer::VoiceMode::Disabled,
        wantCapture && !testMicrophone && v.lastTransmit >= 0 && now - v.lastTransmit < .1,
        v.capturing ? v.encoder.levelDb() : -96, message};
    return result;
}
viewer::VoiceStatus ClientVoice::status() const { return impl_->status; }
std::vector<std::uint32_t> ClientVoice::speakers(double now) const {
    std::vector<std::uint32_t> result;
    for (const auto& [id, speaker] : impl_->speakers)
        if (now - speaker->lastPacket < .25) result.push_back(id);
    return result;
}
void ClientVoice::retainPlayers(const std::vector<std::uint32_t>& players) {
    for (auto it = impl_->speakers.begin(); it != impl_->speakers.end();)
        if (std::find(players.begin(), players.end(), it->first) == players.end()) it = impl_->speakers.erase(it);
        else ++it;
}
}
