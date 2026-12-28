#include "radio_audio.hpp"
#include "audio_wave.hpp"
#define AL_ALEXT_PROTOTYPES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
RadioAudio::~RadioAudio() {
    if (sources_[0]) alDeleteSources(ALsizei(sources_.size()), sources_.data());
    if (filter_) alDeleteFilters(1, &filter_);
    if (buffer_) alDeleteBuffers(1, &buffer_);
}

void RadioAudio::load() {
    // One seekable mono buffer for every receiver. Bound custom --audio-dir
    // replacements to 8 MiB of PCM, regardless of the advertised sample rate.
    AudioWave wave(path_);
    if (wave.channels() != 1 || wave.frames() > 4 * 1024 * 1024)
        throw std::runtime_error("Radio requires mono PCM16 up to 8 MiB: " + path_.string());
    rate_ = wave.sampleRate();
    frames_ = int(wave.frames());
    const auto samples = wave.read(frames_);
    alGenBuffers(1, &buffer_);
    alBufferData(buffer_, AL_FORMAT_MONO16, samples.data(), ALsizei(samples.size() * sizeof(samples[0])), rate_);
    alGenSources(ALsizei(sources_.size()), sources_.data());
    for (const auto source : sources_) {
        alSourcei(source, AL_BUFFER, ALint(buffer_));
        alSourcei(source, AL_LOOPING, AL_TRUE);
        alSourcef(source, AL_ROLLOFF_FACTOR, 0); // carRadioMix already accounts for distance.
    }
    if (alGetError() != AL_NO_ERROR) throw std::runtime_error("Cannot allocate car radio sources");
    if (alcIsExtensionPresent(alcGetContextsDevice(alcGetCurrentContext()), ALC_EXT_EFX_NAME)) {
        alGenFilters(1, &filter_);
        if (filter_) alFilteri(filter_, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
        if (alGetError() != AL_NO_ERROR) {
            if (filter_) alDeleteFilters(1, &filter_);
            filter_ = 0; // Keep the gain falloff without EFX.
        }
    }
}

void RadioAudio::update(const CarRadioMix& mix, double seconds, bool underwater) {
    std::size_t count = 0;
    while (count < sources_.size() && mix.speakers[count].gain > 0) ++count;
    if (count < playing_) alSourceStopv(ALsizei(playing_ - count), sources_.data() + count);
    playing_ = std::min(count, playing_);
    if (!count) return;
    if (!buffer_) load();

    // Follow the broadcast across entry, exit and late joins. Ignore ordinary
    // snapshot jitter, including near the seam between the last and first sample.
    const int target = int(std::fmod(seconds * rate_, frames_));
    ALint offset = target;
    if (playing_) alGetSourcei(sources_[0], AL_SAMPLE_OFFSET, &offset);
    const int drift = std::abs(target - offset);
    const bool seek = std::min(drift, frames_ - drift) > rate_ / 10;
    for (std::size_t i = 0; i < count; ++i) {
        const auto source = sources_[i];
        const auto& speaker = mix.speakers[i];
        alSourcei(source, AL_SOURCE_RELATIVE, speaker.interior ? AL_TRUE : AL_FALSE);
        alSource3f(source, AL_POSITION, speaker.position.x, speaker.position.y, speaker.position.z);
        alSourcef(source, AL_GAIN, speaker.gain);
        const float clarity = underwater ? std::min(speaker.clarity, .06f) : speaker.clarity;
        if (filter_ && clarity_[i] != clarity) {
            // EFX copies the filter parameters into each source at attachment.
            alFilterf(filter_, AL_LOWPASS_GAINHF, clarity);
            alSourcei(source, AL_DIRECT_FILTER, clarity < 1 ? ALint(filter_) : AL_FILTER_NULL);
            clarity_[i] = clarity;
        }
        if (seek || i >= playing_) alSourcei(source, AL_SAMPLE_OFFSET, seek ? target : offset);
    }
    if (count > playing_) alSourcePlayv(ALsizei(count - playing_), sources_.data() + playing_);
    playing_ = count;
    if (alGetError() != AL_NO_ERROR) throw std::runtime_error("Cannot play car radio");
}
} // namespace viewer
