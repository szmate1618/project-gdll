#include "voice_codec.hpp"
#include "client/voice.hpp"
#include <AL/al.h>
#include <AL/alc.h>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
multiplayer::VoicePcm tone(int amplitude) {
    multiplayer::VoicePcm result{};
    for (std::size_t i = 0; i < result.size(); ++i)
        result[i] = static_cast<std::int16_t>(amplitude * std::sin(i * 2 * 3.141592653589793 * 400 / multiplayer::voiceSampleRate));
    return result;
}
void codec() {
    using namespace multiplayer;
    viewer::VoiceSettings settings;
    VoiceEncoder encoder;
    require(encoder.process(tone(5000), settings, false).empty(), "PTT must not transmit without its key");
    auto packets = encoder.process(tone(5000), settings, true);
    require(packets.size() == 1, "PTT must not send audio from before its key press");
    require(encoder.process(tone(5000), settings, false).empty(), "Releasing PTT must stop immediately");
    encoder.reset(); settings.mode = viewer::VoiceMode::Activation;
    for (int i = 0; i < 4; ++i) require(encoder.process(tone(100), settings, false).empty(), "Quiet background must stay below activation");
    packets = encoder.process(tone(5000), settings, false);
    require(packets.size() == 4, "Activation must include pre-roll to retain the start of speech");
    require(encoder.levelDb() > settings.thresholdDb, "Live input meter must reflect captured audio");
    for (int i = 0; i < 10; ++i) require(!encoder.process({}, settings, false).empty(), "Short pauses must not cut off speech");
    require(encoder.process({}, settings, false).empty(), "Transmission must stop after the pause allowance");
    encoder.reset();
    require(encoder.process({}, settings, false).empty(), "Mute/focus reset must clear activation hangover");
    settings.microphoneGain = 0;
    require(encoder.process(tone(5000), settings, false).empty(), "Zero sensitivity must silence microphone input");
    settings.microphoneGain = 4;
    require(!encoder.process(tone(200), settings, false).empty(), "Microphone gain must affect the activation level");
    settings.mode = viewer::VoiceMode::Disabled;
    require(encoder.process(tone(5000), settings, true).empty(), "Disabled voice must never transmit");

    settings = {}; encoder.reset(); packets.clear();
    for (int i = 0; i < 12; ++i) packets.push_back(encoder.process(tone(5000), settings, true).front());
    VoiceDecoder ordered, reordered;
    for (int i = 0; i < 5; ++i) require(ordered.receive(packets[i], 0), "Valid Opus frame was rejected");
    for (int i : {1, 0, 4, 2, 3}) require(reordered.receive(packets[i], 0), "Initial packet reordering lost speech");
    require(!ordered.receive(packets[0], 0), "Duplicate frames must be rejected");
    require(!ordered.pull(.04), "Jitter buffer must wait before beginning playback");
    double energy = 0;
    for (int i = 0; i < 5; ++i) {
        const auto a = ordered.pull(.06 + i * .02), b = reordered.pull(.06 + i * .02);
        require(a && b && *a == *b, "Packet reordering must produce the same decoded speech");
        for (const auto sample : *a) energy += double(sample) * sample;
    }
    require(energy > 1e6, "Decoded voice must contain the transmitted signal");
    require(!ordered.receive(packets[0], .14), "Late packets must not replay old speech");
    require(ordered.pull(.16).has_value(), "Brief packet loss must use concealment");
    for (int i = 0; i < 10; ++i) (void)ordered.pull(.18 + i * .02);
    require(!ordered.pull(.5), "Concealment must end rather than generating endless audio");
    VoiceDecoder bounded;
    for (auto packet : packets) { packet.sequence += UINT32_MAX - 4; bounded.receive(packet, 0); }
    require(bounded.queued() <= 10, "Voice queues must stay bounded, including across sequence wrap");
    require(bounded.pull(1).has_value() && bounded.queued() <= 2, "A stall must discard old queued speech");
    require(!bounded.receive(VoicePacket{1, 100, {}}, 2), "Empty voice frames must be rejected");
    require(!bounded.receive(VoicePacket{1, 100, std::vector<std::uint8_t>(maxVoicePacketBytes + 1)}, 2), "Oversized frames must be rejected");
    VoiceDecoder restarted;
    require(restarted.receive(packets[0], 0), "Initial utterance must be accepted");
    encoder.reset();
    auto newUtterance = encoder.process(tone(5000), settings, true).front();
    require(newUtterance.generation != packets[0].generation, "Capture restart must identify a new codec stream");
    require(restarted.receive(newUtterance, .1) && restarted.queued() == 1,
        "Restarting speech must discard the previous codec state and buffered utterance");
    require(!restarted.receive(packets[1], .11), "Delayed speech from an older utterance must not replace the new stream");
}
void playback() {
    using namespace multiplayer;
    ALCdevice* device = alcOpenDevice(nullptr);
    require(device, "Null playback device must open");
    ALCcontext* context = alcCreateContext(device, nullptr);
    require(context && alcMakeContextCurrent(context), "Null playback context must initialize");
    {
        ClientVoice voice(true);
        viewer::VoiceSettings settings;
        require(voice.update(settings, 0, false, true, false, false).empty(), "Disconnected client must not transmit");
        require(voice.status().available, "Incoming voice must work independently of microphone capture");
        VoiceEncoder encoder;
        for (int i = 0; i < 6; ++i) {
            auto packet = encoder.process(tone(5000), settings, true).front(); packet.player = 2;
            voice.receive(packet, i * .02);
            voice.update(settings, i * .02, false, true, false, false);
        }
        require(voice.speakers(.12) == std::vector<std::uint32_t>{2}, "Speaking indicators must follow received voice");
        require(alGetError() == AL_NO_ERROR, "Voice streaming must not cause OpenAL errors");
        voice.action(viewer::VoiceAction::ToggleMute);
        voice.update(settings, .12, false, true, false, false);
        require(voice.status().muted && !voice.speakers(.12).empty(), "Self mute must preserve incoming voice");
        voice.action(viewer::VoiceAction::ToggleDeafen);
        voice.update(settings, .13, false, true, false, false);
        require(voice.status().deafened && voice.status().muted && voice.speakers(.13).empty(), "Deafen must stop incoming and outgoing voice");
        voice.action(viewer::VoiceAction::ToggleDeafen);
        voice.update(settings, .14, false, true, false, false);
        require(!voice.status().deafened && voice.status().muted, "Undeafen must preserve explicit microphone mute");
        auto speech = encoder.process(tone(5000), settings, true).front(); speech.player = 2;
        voice.receive(speech, .14);
        voice.update(settings, .14, true, false, false, false);
        require(!voice.speakers(.14).empty(), "Losing focus alone must keep incoming voice");
        voice.suspend();
        require(voice.speakers(.14).empty() && voice.status().muted, "Suspension must discard speech and preserve mute");
        settings.mode = viewer::VoiceMode::Disabled;
        voice.update(settings, .15, false, true, false, false);
        auto packet = encoder.process(tone(5000), {}, true).front(); packet.player = 2;
        voice.receive(packet, .16);
        require(voice.speakers(.16).empty(), "Disabled voice must not play incoming packets");
    }
    require(alGetError() == AL_NO_ERROR, "Destroying voice playback must release sources and buffers cleanly");
    alcMakeContextCurrent(nullptr); alcDestroyContext(context); alcCloseDevice(device);
    ClientVoice disabled(false);
    require(disabled.update({}, 0, true, true, true, true).empty() && !disabled.status().available,
        "No-audio mode must skip capture and playback");
}
}
int main() {
    try { codec(); playback(); std::cout << "Opus voice, activation, jitter and playback tests passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
