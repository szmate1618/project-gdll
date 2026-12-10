#include "weather_shelter.hpp"

#define AL_ALEXT_PROTOTYPES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
constexpr auto checkInterval = std::chrono::milliseconds(100);
constexpr float fadeSeconds = .3f;
}

WeatherShelter::WeatherShelter(std::uint32_t source, float outdoorGain, const std::function<bool()>& indoors,
                               Clock::time_point now)
    : source_(source), indoors_(indoors), lastUpdate_(now), nextCheck_(now + checkInterval),
      inside_(indoors_()), mix_(inside_ ? 1.f : 0.f), outdoorGain_(outdoorGain) {
    // Keep the gain fade even on a backend without EFX.
    if (alcIsExtensionPresent(alcGetContextsDevice(alcGetCurrentContext()), ALC_EXT_EFX_NAME)) {
        alGenFilters(1, &filter_);
        if (filter_) alFilteri(filter_, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
        if (alGetError() != AL_NO_ERROR) {
            if (filter_) alDeleteFilters(1, &filter_);
            filter_ = 0;
        }
    }
    if (inside_) apply();
    else alSourcef(source_, AL_GAIN, outdoorGain_);
}

WeatherShelter::~WeatherShelter() {
    if (filter_) alDeleteFilters(1, &filter_);
}

void WeatherShelter::update(Clock::time_point now) {
    if (now >= nextCheck_) {
        inside_ = indoors_();
        nextCheck_ = now + checkInterval;
    }
    const float elapsed = std::chrono::duration<float>(now - lastUpdate_).count();
    lastUpdate_ = now;
    const float next = std::clamp(mix_ + (inside_ ? elapsed : -elapsed) / fadeSeconds, 0.f, 1.f);
    if (next == mix_) return;
    mix_ = next;
    apply();
}

void WeatherShelter::setOutdoorGain(float gain) {
    outdoorGain_ = gain;
    alSourcef(source_, AL_GAIN, outdoorGain_ * std::pow(.4f, mix_));
}

void WeatherShelter::apply() {
    // Interpolate in decibels. Indoors the source is about 8 dB quieter
    // and the EFX high-frequency gain reaches 0.1.
    setOutdoorGain(outdoorGain_);
    if (!filter_) return;
    if (mix_ > 0) alFilterf(filter_, AL_LOWPASS_GAINHF, std::pow(.1f, mix_));
    // EFX copies the filter parameters on attachment. Detach when outdoors.
    alSourcei(source_, AL_DIRECT_FILTER, mix_ > 0 ? static_cast<ALint>(filter_) : AL_FILTER_NULL);
}

} // namespace viewer
