#include "rain_audio.hpp"

#define AL_ALEXT_PROTOTYPES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace std::chrono_literals;
constexpr int rate = 48000, frames = rate / 10;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Measure the actual stereo mix after giving OpenAL time to ramp source gains.
std::array<double, 2> levels(ALCdevice* device) {
    std::array<float, frames * 2> output{};
    alcRenderSamplesSOFT(device, output.data(), frames);
    std::array<double, 2> energy{};
    for (int i = frames / 2; i < frames; ++i)
        for (int c = 0; c < 2; ++c) {
            const auto sample = output[2 * i + c];
            energy[c] += sample * sample;
        }
    return {std::sqrt(energy[0]), std::sqrt(energy[1])};
}

void checkRain(ALCdevice* device) {
    // Independent low and high tones let us distinguish muffling from a volume change.
    std::array<std::int16_t, frames * 2> samples{};
    for (int i = 0; i < frames; ++i) {
        const double phase = 2 * 3.141592653589793 * i / rate;
        samples[2 * i] = static_cast<std::int16_t>(12000 * std::sin(200 * phase));
        samples[2 * i + 1] = static_cast<std::int16_t>(12000 * std::sin(10000 * phase));
    }
    ALuint buffer, source;
    alGenBuffers(1, &buffer);
    alBufferData(buffer, AL_FORMAT_STEREO16, samples.data(), sizeof(samples), rate);
    alGenSources(1, &source);
    alSourcei(source, AL_BUFFER, buffer);
    alSourcei(source, AL_LOOPING, AL_TRUE);
    alSourcef(source, AL_GAIN, viewer::RainAudio::outdoorGain);
    alSourcePlay(source);
    const auto original = levels(device);
    bool inside = false;
    {
        const viewer::RainAudio::Clock::time_point start{};
        viewer::RainAudio rain(source, [&] { return inside; }, start);
        inside = true;
        rain.update(start + 150ms);
        const auto entering = levels(device);
        rain.update(start + 400ms);
        const auto covered = levels(device);
        const double low = covered[0] / original[0], high = covered[1] / original[1];
        std::cout << "Indoor rain change at 200 Hz and 10 kHz: "
                  << 20 * std::log10(low) << " dB, " << 20 * std::log10(high) << " dB\n";
        require(low > .25 && low < .6 && high < low * .3, "Indoor rain should be quieter and lose treble");
        require(entering[0] < original[0] && entering[0] > covered[0], "Entering must fade the rain");
        rain.setIntensity(.5f);
        const auto drizzle = levels(device);
        for (int i = 0; i < 2; ++i)
            require(std::abs(drizzle[i] / covered[i] - .5) < .02,
                    "Rain intensity must scale the indoor mix without removing muffling");
        rain.setIntensity(1.f);
        inside = false;
        rain.update(start + 550ms);
        const auto leaving = levels(device);
        require(leaving[1] > covered[1] && leaving[1] < original[1], "Leaving must fade the treble back in");
        rain.update(start + 900ms);
        const auto restored = levels(device);
        for (int i = 0; i < 2; ++i)
            require(std::abs(restored[i] / original[i] - 1) < .01, "Outdoor rain must recover its original mix");
    }
    alDeleteSources(1, &source);
    alDeleteBuffers(1, &buffer);
    require(alGetError() == AL_NO_ERROR && alcGetError(device) == ALC_NO_ERROR, "Rain audio backend error");
}
}

int main() {
    auto* device = alcLoopbackOpenDeviceSOFT(nullptr);
    if (!device) return 1;
    const ALCint attributes[]{ALC_FORMAT_CHANNELS_SOFT, ALC_STEREO_SOFT, ALC_FORMAT_TYPE_SOFT, ALC_FLOAT_SOFT,
                              ALC_FREQUENCY, rate, ALC_HRTF_SOFT, ALC_FALSE, 0};
    auto* context = alcCreateContext(device, attributes);
    int result = 0;
    try {
        require(context && alcMakeContextCurrent(context), "Cannot create OpenAL loopback context");
        checkRain(device);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    alcMakeContextCurrent(nullptr);
    if (context) alcDestroyContext(context);
    alcCloseDevice(device);
    return result;
}
