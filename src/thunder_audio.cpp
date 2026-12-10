#include "thunder_audio.hpp"
#include "audio_wave.hpp"
#include "day_night.hpp"

#include <AL/al.h>
#include <iostream>
#include <stdexcept>

namespace viewer {
ThunderAudio::Voice::~Voice() {
    if (source) alDeleteSources(1, &source);
    if (buffer) alDeleteBuffers(1, &buffer);
}

void ThunderAudio::strike(const LightningStrike& strike, Clock::time_point now) {
    // Both strokes, including a frozen frame, represent a single sound.
    if (lastSeed_ == strike.seed) return;
    lastSeed_ = strike.seed;
    if (pending_) return; // Fast-forward must not build up a backlog.

    const float seconds = strike.distanceMeters() / 343.f;
    const bool close = seconds < 3.f;
    const bool alternate = strike.seed & 1u;
    const char* file = close ? (alternate ? "thunder_close2.wav" : "thunder_close.wav")
                             : (alternate ? "thunder_distant2.wav" : "thunder_distant.wav");
    // The rolling recordings sustain more energy than the short cracks.
    const float gain = close ? 1.f - .12f * (seconds - 1.f) : .28f - .05f * (seconds - 3.f);
    const float pitch = .96f + .08f * float((strike.seed >> 1) & 255u) / 255.f;
    const auto delay = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(seconds));
    pending_ = Arrival{now + delay, file, gain, pitch};
}

void ThunderAudio::play(const Arrival& arrival, Clock::time_point now) {
    AudioWave wave(directory_ / arrival.file);
    if (wave.channels() != 1 || wave.seconds() > 10)
        throw std::runtime_error("Thunder requires a mono WAV of at most ten seconds");
    const auto samples = wave.read(static_cast<std::size_t>(wave.frames()));
    auto& voice = voice_.emplace();
    alGenBuffers(1, &voice.buffer);
    alBufferData(voice.buffer, AL_FORMAT_MONO16, samples.data(),
                 static_cast<ALsizei>(samples.size() * sizeof(std::int16_t)), wave.sampleRate());
    alGenSources(1, &voice.source);
    if (alGetError() != AL_NO_ERROR) throw std::runtime_error("Cannot allocate thunder voice");
    alSourcei(voice.source, AL_BUFFER, static_cast<ALint>(voice.buffer));
    alSourcei(voice.source, AL_SOURCE_RELATIVE, AL_TRUE);
    alSourcef(voice.source, AL_ROLLOFF_FACTOR, 0);
    alSourcef(voice.source, AL_PITCH, arrival.pitch);
    if (indoors_) voice.shelter.emplace(voice.source, arrival.gain, indoors_, now);
    else alSourcef(voice.source, AL_GAIN, arrival.gain);
    alSourcePlay(voice.source);
    if (alGetError() != AL_NO_ERROR) throw std::runtime_error("Cannot start thunder voice");
}

void ThunderAudio::update(Clock::time_point now) {
    if (pending_ && now >= pending_->due) {
        try { play(*pending_, now); }
        catch (const std::exception& error) {
            std::cerr << "Thunder skipped: " << error.what() << '\n';
            voice_.reset();
        }
        pending_.reset();
    } else if (voice_) {
        ALint state = AL_STOPPED;
        alGetSourcei(voice_->source, AL_SOURCE_STATE, &state);
        if (state != AL_PLAYING) voice_.reset();
        else if (voice_->shelter) voice_->shelter->update(now);
    }
}
} // namespace viewer
