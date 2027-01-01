#include "audio.hpp"
#include "audio_suspension.hpp"
#include "audio_wave.hpp"
#include "bird_sounds.hpp"
#include "impact_audio.hpp"
#include "radio_audio.hpp"
#include "thunder_audio.hpp"
#include "weather_shelter.hpp"
#include "weather.hpp"

#define AL_ALEXT_PROTOTYPES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_set>

namespace viewer {
namespace {
constexpr std::size_t effectCount = static_cast<std::size_t>(AudioEffect::count);
constexpr std::array<const char*, static_cast<std::size_t>(AudioEffect::punchAir)> effectFiles{
    "footstep.wav", "landing.wav", "pistol.wav", "smg.wav", "sniper.wav",
    "shotgun.wav", "reload.wav", "zombie.wav", "footstep2.wav", "footstep3.wav", "footstep4.wav",
    "zombie2.wav", "zombie3.wav", "huh.wav", "intrigued.wav", "chase.wav", "chase2.wav",
    "door_latch.wav", "door_slam.wav", "empty_click.wav", "reload_rifle.wav", "reload_shotgun.wav", "explosion.wav",
    "rustle.wav", "rustle2.wav", "rustle3.wav", "dry_rustle.wav", "dry_rustle2.wav", "twig_snap.wav",
    "window_break.wav", "horn_car.wav", "horn_ural.wav", "horn_kei.wav"};
constexpr std::size_t streamBufferCount = 4, streamBufferFrames = 4096;
constexpr std::size_t maxAmbienceLoopBytes = 3 * 1024 * 1024;

void checkAudio(const char* operation) {
    if (const auto error = alGetError(); error != AL_NO_ERROR)
        throw std::runtime_error(std::string(operation) + " (OpenAL error " + std::to_string(error) + ")");
}
bool finite(glm::vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
double distanceSquared(glm::vec3 a, glm::vec3 b) {
    const auto delta = glm::dvec3(a) - glm::dvec3(b);
    return glm::dot(delta, delta);
}
ALenum waveFormat(const AudioWave& wave) {
    return wave.channels() == 1 ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16;
}
void upload(ALuint buffer, const AudioWave& wave, const std::vector<std::int16_t>& samples) {
    alBufferData(buffer, waveFormat(wave), samples.data(),
                 static_cast<ALsizei>(samples.size() * sizeof(std::int16_t)), wave.sampleRate());
    checkAudio("Upload audio buffer");
}
ALint sourceState(ALuint source) {
    ALint state = AL_INITIAL;
    alGetSourcei(source, AL_SOURCE_STATE, &state);
    return state;
}
void positionSource(ALuint source, glm::vec3 position) {
    alSource3f(source, AL_POSITION, position.x, position.y, position.z);
}
}

struct AudioSystem::Impl {
    struct Sound { ALuint buffer = 0; double seconds = 0; };
    struct Voice {
        ALuint source = 0;
        std::optional<std::size_t> zombie;
        int priority = 0;
    };
    struct Stream {
        std::unique_ptr<AudioWave> wave;
        ALuint source = 0;
        std::array<ALuint, streamBufferCount> buffers{};
        std::uint64_t framesRead = 0;
        ~Stream() {
            if (source) alDeleteSources(1, &source);
            for (const auto buffer : buffers) if (buffer) alDeleteBuffers(1, &buffer);
        }
        void prepare(const std::filesystem::path& path) {
            wave = std::make_unique<AudioWave>(path);
            // Let the mixer loop short recordings across arbitrarily long
            // frame stalls. Keep the bounded queue for large replacement WAVs.
            if (wave->frames() * wave->channels() * sizeof(std::int16_t) <= maxAmbienceLoopBytes) {
                alGenBuffers(1, &buffers[0]);
                checkAudio("Create ambience loop");
                framesRead = wave->frames();
                upload(buffers[0], *wave, wave->read(static_cast<std::size_t>(framesRead)));
                alSourcei(source, AL_BUFFER, static_cast<ALint>(buffers[0]));
                alSourcei(source, AL_LOOPING, AL_TRUE);
                checkAudio("Attach ambience loop");
                wave.reset();
                return;
            }
            alGenBuffers(static_cast<ALsizei>(buffers.size()), buffers.data());
            checkAudio("Create ambience buffers");
            for (const auto buffer : buffers) fill(buffer);
            alSourceQueueBuffers(source, static_cast<ALsizei>(buffers.size()), buffers.data());
            checkAudio("Queue ambience");
        }
        void fill(ALuint buffer) {
            const auto samples = wave->read(streamBufferFrames, true);
            upload(buffer, *wave, samples);
            framesRead += samples.size() / wave->channels();
        }
        void update() {
            if (!wave) return;
            ALint processed = 0;
            alGetSourcei(source, AL_BUFFERS_PROCESSED, &processed);
            for (ALint i = 0; i < processed; ++i) {
                ALuint buffer = 0;
                alSourceUnqueueBuffers(source, 1, &buffer);
                checkAudio("Unqueue ambience");
                fill(buffer);
                alSourceQueueBuffers(source, 1, &buffer);
            }
            // Large replacement recordings can drain during an app stall.
            if (sourceState(source) != AL_PLAYING) alSourcePlay(source);
            checkAudio("Stream ambience");
        }
    };
    struct RainStream : Stream {
        std::optional<WeatherShelter> shelter;
        void update() {
            if (shelter) shelter->update(WeatherShelter::Clock::now());
            Stream::update();
        }
    };

    ALCdevice* device = nullptr;
    ALCcontext* context = nullptr;
    ALCcontext* previousContext = nullptr;
    std::optional<AudioSuspension> suspension;
    bool ready = false, hrtf = false, underwater = false;
    float masterGain = 1;
    ALuint waterFilter = 0;
    glm::vec3 listener{0};
    std::array<Sound, effectCount> sounds{};
    std::vector<Voice> effects, zombies;
    struct HornVoice {
        ALuint source = 0;
        std::optional<std::size_t> car;
    };
    std::array<HornVoice, std::tuple_size_v<HornMix>> horns{};
    ALuint sprayBuffer=0;
    struct SprayVoice {
        ALuint source=0;
        std::optional<std::size_t> player;
    };
    std::array<SprayVoice,4> sprays{};
    std::unique_ptr<Stream> wind;
    std::optional<RadioAudio> radio;
    std::unique_ptr<RainStream> rain;
    std::optional<ThunderAudio> thunder;
    std::filesystem::path rainPath;
    std::function<bool()> rainIndoors;
    float rainIntensity = 0, windStrength = 0;
    std::unique_ptr<ImpactAudio> impacts;

    void loadSplash() {
        // A short wash of filtered noise with a trailing scatter of rising
        // bubble tones. Reuse a single mono buffer at different pitches.
        constexpr int rate = 24000;
        std::array<std::int16_t,rate/2> samples{};
        std::uint32_t seed = 0x46a9123u;
        const auto random = [&] {
            seed = 1664525u*seed + 1013904223u;
            return float(seed >> 8)/16777216.f;
        };
        float low = 0, high = 0;
        for (std::size_t i=0; i<samples.size(); ++i) {
            const float t = float(i)/rate, noise = random()*2-1;
            low += .24f*(noise-low);
            high += .035f*(noise-high);
            const float wash = (1-std::exp(-250*t))*std::exp(-12*t);
            samples[i] = std::int16_t((low+.4f*high)*19500*wash);
        }
        for (int j=0; j<55; ++j) {
            const int start = int(rate*.3f*random());
            const float frequency = 250+1700*random();
            for (int i=0; i<rate/10; ++i) {
                const float t = float(i)/rate;
                const float tone = std::sin(6.283185f*frequency*t*(1+4*t))*std::exp(-70*t);
                samples[start+i] = std::int16_t(std::clamp(samples[start+i]+tone*1700,-32767.f,32767.f));
            }
        }
        auto& sound = sounds[static_cast<std::size_t>(AudioEffect::splash)];
        alGenBuffers(1,&sound.buffer);
        alBufferData(sound.buffer,AL_FORMAT_MONO16,samples.data(),sizeof(samples),rate);
        checkAudio("Create splash effect");
        sound.seconds = .5;
    }

    ~Impl() {
        suspension.reset(); // Join the lock watcher before closing its device.
        if (context) {
            alcMakeContextCurrent(context);
            wind.reset();
            radio.reset();
            rain.reset();
            thunder.reset();
            for (const auto& voice : effects) if (voice.source) alDeleteSources(1, &voice.source);
            for (const auto& voice : zombies) if (voice.source) alDeleteSources(1, &voice.source);
            for (const auto& voice : horns) if (voice.source) alDeleteSources(1, &voice.source);
            for (const auto& voice : sprays) if (voice.source) alDeleteSources(1,&voice.source);
            if (sprayBuffer) alDeleteBuffers(1,&sprayBuffer);
            for (const auto& sound : sounds) if (sound.buffer) alDeleteBuffers(1, &sound.buffer);
            if (waterFilter) alDeleteFilters(1,&waterFilter);
            impacts.reset(); // Sources must release their cached buffers first.
            alcMakeContextCurrent(previousContext);
            alcDestroyContext(context);
        }
        if (device) alcCloseDevice(device);
    }

    // A short, band-limited air sweep. Generate once on the same thread
    // that owns the other mono effects. There is no impact transient.
    void loadPunchAir() {
        constexpr int rate = 24000;
        std::array<std::int16_t, rate / 7> samples{};
        std::uint32_t random = 0x185c27u;
        float low = 0, high = 0;
        for (std::size_t i = 0; i < samples.size(); ++i) {
            random = random * 1664525u + 1013904223u;
            const float noise = float(random >> 8) / 8388608.f - 1.f;
            const float t = float(i) / float(samples.size() - 1);
            const float envelope = std::sin(3.14159265f * t);
            high += (.39f - .26f*t) * (noise - high);
            low += .075f * (noise - low);
            samples[i] = static_cast<std::int16_t>(14500 * envelope * envelope * (high - low));
        }
        auto& sound = sounds[static_cast<std::size_t>(AudioEffect::punchAir)];
        alGenBuffers(1, &sound.buffer);
        alBufferData(sound.buffer, AL_FORMAT_MONO16, samples.data(), sizeof(samples), rate);
        checkAudio("Create punch sweep");
        sound.seconds = double(samples.size()) / rate;
    }

    // A continuous, high-passed jet. Loop noise instead of retriggering
    // short bursts at the simulation or network update frequency.
    void loadSpray() {
        constexpr int rate=24000;
        std::array<std::int16_t,rate> samples{};
        std::uint32_t seed=0x94bc2u;
        float low=0, high=0;
        for (auto& sample:samples) {
            seed=1664525u*seed+1013904223u;
            const float noise=float(seed>>8)/8388608.f-1.f;
            high+=.82f*(noise-high);
            low+=.38f*(noise-low);
            sample=static_cast<std::int16_t>(17000*(high-low));
        }
        alGenBuffers(1,&sprayBuffer);
        alBufferData(sprayBuffer,AL_FORMAT_MONO16,samples.data(),sizeof(samples),rate);
        for (auto& voice:sprays) {
            alGenSources(1,&voice.source);
            alSourcei(voice.source,AL_BUFFER,ALint(sprayBuffer));
            alSourcei(voice.source,AL_LOOPING,AL_TRUE);
            alSourcef(voice.source,AL_REFERENCE_DISTANCE,1.f);
            alSourcef(voice.source,AL_GAIN,.38f);
        }
        checkAudio("Create spray hiss");
    }

    void loadEffect(std::size_t index, const std::filesystem::path& path) {
        try {
            AudioWave wave(path);
            // Positional effects must be mono. Bound preload memory, even for
            // a mistakenly supplied long recording; ambience has its own path.
            if (wave.channels() != 1 || wave.seconds() > 10)
                throw std::runtime_error("Effects require mono PCM16 WAV, at most 10 seconds: " + path.string());
            const auto samples = wave.read(static_cast<std::size_t>(wave.frames()));
            auto& sound = sounds[index];
            alGenBuffers(1, &sound.buffer);
            checkAudio("Create effect buffer");
            upload(sound.buffer, wave, samples);
            sound.seconds = wave.seconds();
        } catch (const std::exception& error) {
            auto& sound = sounds[index];
            if (sound.buffer) alDeleteBuffers(1, &sound.buffer);
            sound = {};
            std::cerr << "Audio effect skipped: " << error.what() << '\n';
        }
    }

    template<class T, class Configure>
    void startStream(std::unique_ptr<T>& slot, const std::filesystem::path& path, Configure configure) {
        try {
            auto stream = std::make_unique<T>();
            alGenSources(1, &stream->source);
            checkAudio("Create ambience source");
            alSourcei(stream->source, AL_SOURCE_RELATIVE, AL_TRUE);
            alSourcef(stream->source, AL_ROLLOFF_FACTOR, 0);
            stream->prepare(path);
            configure(*stream);
            alSourcePlay(stream->source);
            checkAudio("Start ambience");
            slot = std::move(stream);
        } catch (const std::exception& error) {
            std::cerr << "Audio ambience skipped: " << error.what() << '\n';
        }
    }

    void setRain(float intensity) {
        if (rainPath.empty() || intensity == rainIntensity) return;
        // Only try opening the file on the dry-to-wet edge. Missing assets
        // or a failed stream must not trigger a retry on every frame.
        const bool start = rainIntensity == 0;
        rainIntensity = intensity;
        if (intensity == 0) {
            rain.reset();
            return;
        }
        const float gain = .4f * intensity;
        if (start) {
            startStream(rain, rainPath, [&](RainStream& stream) {
                if (rainIndoors)
                    stream.shelter.emplace(stream.source, gain, rainIndoors, WeatherShelter::Clock::now());
                else alSourcef(stream.source, AL_GAIN, gain);
            });
        } else if (rain) {
            if (rain->shelter) rain->shelter->setOutdoorGain(gain);
            else alSourcef(rain->source, AL_GAIN, gain);
        }
    }

    void initializeEffects(const AudioOptions& options) {
        radio.emplace(options.directory / "car_radio.wav");
        for (std::size_t i = 0; i < effectFiles.size(); ++i) loadEffect(i, options.directory / effectFiles[i]);
        loadPunchAir();
        if (options.effectVoices) loadSpray();
        loadSplash();
        for (auto effect : {AudioEffect::birdCall, AudioEffect::birdWings, AudioEffect::birdPass, AudioEffect::birdImpact}) {
            const auto samples = birdSound(effect);
            auto& sound = sounds[static_cast<std::size_t>(effect)];
            alGenBuffers(1, &sound.buffer);
            alBufferData(sound.buffer, AL_FORMAT_MONO16, samples.data(),
                         static_cast<ALsizei>(samples.size() * sizeof(samples[0])), birdSoundRate);
            checkAudio("Create bird effect");
            sound.seconds = double(samples.size()) / birdSoundRate;
        }
        impacts = std::make_unique<ImpactAudio>(options.directory);
        if (options.effectVoices) for (auto& voice : horns) {
            alGenSources(1, &voice.source);
            checkAudio("Create horn source");
            alSourcef(voice.source, AL_REFERENCE_DISTANCE, 4.f);
        }
        effects.resize(options.effectVoices);
        zombies.resize(options.zombieVoices);
        for (auto* pool : {&effects, &zombies}) {
            for (auto& voice : *pool) {
                alGenSources(1, &voice.source);
                checkAudio("Create voice pool");
                alSourcef(voice.source, AL_REFERENCE_DISTANCE, 3);
                alSourcef(voice.source, AL_MAX_DISTANCE, 40);
            }
        }
    }

    void initialize(const AudioOptions& options) {
        previousContext = alcGetCurrentContext();
        device = alcOpenDevice(nullptr);
        if (!device) throw std::runtime_error("Cannot open output device");
        const bool supportsHrtf = alcIsExtensionPresent(device, "ALC_SOFT_HRTF") == ALC_TRUE;
        const ALCint attributes[]{ALC_HRTF_SOFT, options.hrtf ? ALC_TRUE : ALC_FALSE, 0};
        context = alcCreateContext(device, supportsHrtf ? attributes : nullptr);
        if (!context && supportsHrtf) {
            alcGetError(device);
            context = alcCreateContext(device, nullptr);
        }
        if (!context || !alcMakeContextCurrent(context)) throw std::runtime_error("Cannot create audio context");
        suspension.emplace(device, options.minimized, options.sessionLocked);
        if (supportsHrtf) {
            ALCint enabled = ALC_FALSE;
            alcGetIntegerv(device, ALC_HRTF_SOFT, 1, &enabled);
            hrtf = enabled == ALC_TRUE;
        }
        alDistanceModel(AL_INVERSE_DISTANCE_CLAMPED);
        alDopplerFactor(0); // Camera teleports/mode switches never create pitch spikes.
        masterGain = options.gain;
        alListenerf(AL_GAIN, masterGain);
        if (alcIsExtensionPresent(device,ALC_EXT_EFX_NAME)) {
            alGenFilters(1,&waterFilter);
            if (waterFilter) {
                alFilteri(waterFilter,AL_FILTER_TYPE,AL_FILTER_LOWPASS);
                alFilterf(waterFilter,AL_LOWPASS_GAINHF,.06f);
            }
            if (alGetError() != AL_NO_ERROR) {
                if (waterFilter) alDeleteFilters(1,&waterFilter);
                waterFilter = 0;
            }
        }
        if (options.effectVoices || options.zombieVoices) initializeEffects(options);
        if (options.ambience) {
            startStream(wind, options.directory / "wind.wav", [](Stream& stream) {
                // Stay silent until the forecast actually calls for wind.
                alSourcef(stream.source, AL_GAIN, 0);
            });
            rainPath = options.directory / "rain.wav";
            rainIndoors = options.rainIndoors;
            if (options.rain) setRain(1.f);
        }
        checkAudio("Initialize audio");
        ready = true;
        std::cout << "Audio: " << reinterpret_cast<const char*>(alGetString(AL_RENDERER))
                  << "; HRTF " << (hrtf ? "enabled" : "unavailable/disabled")
                  << "; " << effects.size() << " effect / " << zombies.size() << " zombie voices\n";
    }

    Voice* selectEffect(glm::vec3 position, bool local) {
        Voice* selected = nullptr;
        double farthest = local ? -1 : distanceSquared(listener, position);
        if (!local && farthest > 40 * 40) return nullptr;
        for (auto& voice : effects) {
            if (sourceState(voice.source) != AL_PLAYING) { selected = &voice; break; }
            ALint relative = AL_FALSE;
            alGetSourcei(voice.source, AL_SOURCE_RELATIVE, &relative);
            if (relative) continue; // World effects cannot evict own-player sounds.
            glm::vec3 existing;
            alGetSource3f(voice.source, AL_POSITION, &existing.x, &existing.y, &existing.z);
            const auto distance = distanceSquared(listener, existing);
            if (distance > farthest) { selected = &voice; farthest = distance; }
        }
        // If every slot is local, reuse local effect sources in round-robin
        // order so sustained automatic fire keeps up without allocating sources.
        if (!selected && local && !effects.empty()) {
            selected = &effects[nextLocal++ % effects.size()];
        }
        return selected;
    }
    void startEffect(Voice& voice, ALuint buffer, glm::vec3 position, float gain, float pitch, bool local) {
        const auto source = voice.source;
        alSourceStop(source);
        alSourcei(source, AL_BUFFER, static_cast<ALint>(buffer));
        alSourcei(source, AL_LOOPING, AL_FALSE);
        alSourcei(source, AL_SOURCE_RELATIVE, local ? AL_TRUE : AL_FALSE);
        positionSource(source, position);
        alSourcef(source, AL_ROLLOFF_FACTOR, local ? 0 : 1);
        alSourcef(source, AL_GAIN, std::min(gain, 1.0f));
        alSourcef(source, AL_PITCH, pitch);
        alSourcePlay(source);
    }
    void play(AudioEffect effect, glm::vec3 position, float gain, float pitch, bool local) {
        const auto index = static_cast<std::size_t>(effect);
        if (!ready || index >= sounds.size() || !sounds[index].buffer ||
            !finite(position) || !std::isfinite(gain) || gain <= 0 ||
            !std::isfinite(pitch) || pitch < 0.5f || pitch > 2) return;
        if (auto* voice = selectEffect(position, local))
            startEffect(*voice, sounds[index].buffer, position, gain, pitch, local);
    }
    void impact(const ImpactSound& sound) {
        if (!ready || !impacts || !validImpactSound(sound) || sound.gain <= 0) return;
        if (sound.shatter) {
            play(AudioEffect::windowBreak, sound.position, sound.gain, 1, false);
            return;
        }
        auto* voice = selectEffect(sound.position, false);
        if (!voice) return;
        std::vector<std::uint32_t> attached;
        attached.reserve(effects.size());
        for (const auto& effect : effects) {
            ALint buffer = 0;
            alGetSourcei(effect.source, AL_BUFFER, &buffer);
            // Even a stopped source keeps its buffer attached in OpenAL.
            if (buffer) attached.push_back(static_cast<std::uint32_t>(buffer));
        }
        const auto buffer = impacts->buffer(sound, attached);
        if (buffer) startEffect(*voice, buffer, sound.position, sound.gain, 1, false);
    }
    std::size_t nextLocal = 0;
};

AudioSystem::AudioSystem(const AudioOptions& options) : impl_(std::make_unique<Impl>()) {
    if (!std::isfinite(options.gain) || options.gain < 0 || options.gain > 1 ||
        options.effectVoices > 128 || options.zombieVoices > 32)
        throw std::invalid_argument("Invalid audio gain or voice limits");
    if (options.enabled) {
        try { impl_->initialize(options); }
        catch (const std::exception& error) {
            std::cerr << "Audio disabled: " << error.what() << '\n';
            impl_.reset(); // Release partial initialization immediately.
        }
    }
}
AudioSystem::~AudioSystem() = default;
bool AudioSystem::enabled() const { return impl_ && impl_->ready; }
bool AudioSystem::hrtfEnabled() const { return enabled() && impl_->hrtf; }
bool AudioSystem::suspended() const { return enabled() && impl_->suspension->suspended(); }

void AudioSystem::updateWindow(bool minimized) {
    if (!enabled()) return;
    impl_->suspension->updateWindow(minimized, [this] {
        // Gameplay can advance while output is frozen. Keep the ambient
        // playheads, but discard old shots, calls and delayed thunder.
        for (const auto* pool : {&impl_->effects, &impl_->zombies})
            for (const auto& voice : *pool) alSourceStop(voice.source);
        impl_->thunder.reset();
    });
}

void AudioSystem::setWeather(const WeatherState& weather) {
    if (!enabled()) return;
    if (impl_->wind && impl_->windStrength != weather.wind) {
        impl_->windStrength = weather.wind;
        alSourcef(impl_->wind->source, AL_GAIN, .18f * weather.wind);
    }
    impl_->setRain(weather.rain);
}

void AudioSystem::setCarRadios(const CarRadioMix& mix, double seconds) {
    if (!enabled() || !impl_->radio) return;
    try {
        impl_->radio->update(mix, seconds, impl_->underwater);
    } catch (const std::exception& error) {
        std::cerr << "Car radio disabled: " << error.what() << '\n';
        impl_->radio.reset(); // A missing replacement WAV must not retry every frame.
    }
}

void AudioSystem::setSprayers(const std::vector<AudioEmitter>& active) {
    if (!enabled() || !impl_->sprayBuffer) return;
    auto& voices=impl_->sprays;
    std::vector<AudioEmitter> nearby;
    for (const auto& source:active)
        if (distanceSquared(source.position,impl_->listener)<15*15) nearby.push_back(source);
    if (nearby.size()>voices.size()) {
        std::partial_sort(nearby.begin(),nearby.begin()+voices.size(),nearby.end(),[&](auto a,auto b) {
            return distanceSquared(a.position,impl_->listener)<distanceSquared(b.position,impl_->listener);
        });
        nearby.resize(voices.size());
    }
    for (auto& voice:voices) if (voice.player && std::none_of(nearby.begin(),nearby.end(),
            [&](const auto& source) { return voice.player==source.id; })) {
        alSourceStop(voice.source);
        voice.player.reset();
    }
    for (const auto& source:nearby) {
        auto voice=std::find_if(voices.begin(),voices.end(),[&](auto& v){ return v.player==source.id; });
        if (voice==voices.end()) voice=std::find_if(voices.begin(),voices.end(),[](auto& v){ return !v.player; });
        if (voice==voices.end()) break;
        positionSource(voice->source,source.position);
        if (!voice->player) {
            voice->player=source.id;
            alSourcePlay(voice->source);
        }
    }
}

void AudioSystem::setHorns(const HornMix& mix) {
    if (!enabled() || impl_->effects.empty()) return;
    auto& voices = impl_->horns;
    for (auto& voice : voices) {
        if (!voice.car || std::any_of(mix.begin(), mix.end(), [&](const auto& s) {
            return s.gain > 0 && s.car == *voice.car;
        })) continue;
        // Let OpenAL ramp down instead of cutting through a loud waveform.
        alSourcef(voice.source, AL_GAIN, 0);
        alSourcei(voice.source, AL_LOOPING, AL_FALSE);
        voice.car.reset();
    }
    for (const auto& sound : mix) {
        if (sound.gain <= 0) continue;
        const auto effect = sound.type == HornType::ural ? AudioEffect::hornUral :
            sound.type == HornType::kei ? AudioEffect::hornKei : AudioEffect::hornCar;
        const auto buffer = impl_->sounds[static_cast<std::size_t>(effect)].buffer;
        if (!buffer) continue;
        auto it = std::find_if(voices.begin(), voices.end(), [&](const auto& v) { return v.car == sound.car; });
        if (it == voices.end()) {
            it = std::find_if(voices.begin(), voices.end(), [](const auto& v) { return !v.car; });
            if (it == voices.end()) break;
            alSourceStop(it->source);
            alSourcei(it->source, AL_BUFFER, ALint(buffer));
            alSourcei(it->source, AL_LOOPING, AL_TRUE);
            alSourcef(it->source, AL_PITCH, sound.pitch);
        }
        positionSource(it->source, sound.position);
        alSourcef(it->source, AL_GAIN, sound.gain);
        if (!it->car) alSourcePlay(it->source);
        it->car = sound.car;
    }
}

void AudioSystem::lightning(const LightningStrike& strike) {
    if (!enabled() || suspended() || impl_->rainPath.empty()) return;
    if (!impl_->thunder) impl_->thunder.emplace(impl_->rainPath.parent_path(), impl_->rainIndoors);
    impl_->thunder->strike(strike, ThunderAudio::Clock::now());
}

void AudioSystem::setUnderwater(bool underwater) {
    if (!enabled() || underwater == impl_->underwater) return;
    impl_->underwater = underwater;
    setGain(impl_->masterGain);
    if (!impl_->waterFilter) return;
    const ALint filter = underwater ? ALint(impl_->waterFilter) : AL_FILTER_NULL;
    for (const auto* pool : {&impl_->effects,&impl_->zombies})
        for (const auto& voice : *pool) alSourcei(voice.source,AL_DIRECT_FILTER,filter);
    if (impl_->wind) alSourcei(impl_->wind->source,AL_DIRECT_FILTER,filter);
    for (const auto& voice : impl_->horns) if (voice.source) alSourcei(voice.source, AL_DIRECT_FILTER, filter);
    for (const auto& voice : impl_->sprays) if (voice.source) alSourcei(voice.source,AL_DIRECT_FILTER,filter);
    // Rain and thunder keep their independent shelter filters.
}

void AudioSystem::setGain(float gain) {
    if (!std::isfinite(gain) || gain < 0 || gain > 1)
        throw std::invalid_argument("Audio gain must be between 0 and 1");
    if (!enabled()) return;
    impl_->masterGain = gain;
    alListenerf(AL_GAIN, gain * (impl_->underwater ? .48f : 1.f));
}

void AudioSystem::setListener(glm::vec3 eye, glm::vec3 forward, glm::vec3 up) {
    if (!enabled() || !finite(eye) || !finite(forward) || !finite(up) ||
        glm::length(forward) < 1e-5f || glm::length(glm::cross(forward, up)) < 1e-5f) return;
    forward = glm::normalize(forward);
    up = glm::normalize(up - forward * glm::dot(up, forward));
    // Runtime and OpenAL use the same right-handed frame; do not negate Z.
    const ALfloat orientation[]{forward.x, forward.y, forward.z, up.x, up.y, up.z};
    impl_->listener = eye;
    alListener3f(AL_POSITION, eye.x, eye.y, eye.z);
    alListenerfv(AL_ORIENTATION, orientation);
}

void AudioSystem::play(AudioEffect effect, glm::vec3 position, float gain, float pitch) {
    if (enabled() && !suspended()) impl_->play(effect, position, gain, pitch, false);
}
void AudioSystem::impact(const ImpactSound& sound) {
    if (!enabled() || suspended()) return;
    try { impl_->impact(sound); }
    catch (const std::exception& e) { std::cerr << "Impact sound skipped: " << e.what() << '\n'; }
}
void AudioSystem::playLocal(AudioEffect effect, float gain) {
    if (enabled() && !suspended()) impl_->play(effect, {0, 0, -0.5f}, gain, 1, true);
}

std::vector<std::size_t> AudioSystem::setZombieEmitters(const std::vector<AudioEmitter>& candidates) {
    if (!enabled()) return {};
    auto& state = *impl_;
    std::vector<AudioEmitter> selected;
    for (const auto& candidate : candidates)
        if (finite(candidate.position) && distanceSquared(candidate.position, state.listener) <= 40 * 40)
            selected.push_back(candidate);
    std::sort(selected.begin(), selected.end(), [&](const auto& a, const auto& b) {
        const auto da = distanceSquared(a.position, state.listener), db = distanceSquared(b.position, state.listener);
        return da == db ? a.id < b.id : da < db;
    });
    std::unordered_set<std::size_t> ids;
    selected.erase(std::remove_if(selected.begin(), selected.end(), [&](const auto& emitter) {
        return !ids.insert(emitter.id).second;
    }), selected.end());
    if (selected.size() > state.zombies.size()) selected.resize(state.zombies.size());
    for (auto& voice : state.zombies) {
        if (!voice.zombie) continue;
        if (std::none_of(selected.begin(), selected.end(), [&](const auto& emitter) { return emitter.id == *voice.zombie; })) {
            alSourceStop(voice.source);
            voice.zombie.reset();
            voice.priority = 0;
        }
    }
    for (const auto& emitter : selected) {
        auto found = std::find_if(state.zombies.begin(), state.zombies.end(), [&](const auto& voice) {
            return voice.zombie == emitter.id;
        });
        if (found == state.zombies.end()) {
            found = std::find_if(state.zombies.begin(), state.zombies.end(), [](const auto& voice) { return !voice.zombie; });
            if (found == state.zombies.end()) continue;
            found->zombie = emitter.id;
            found->priority = 0;
        }
        positionSource(found->source, emitter.position);
    }
    std::vector<std::size_t> result;
    for (const auto& emitter : selected) result.push_back(emitter.id);
    return result;
}

bool AudioSystem::playZombie(std::size_t id, AudioEffect effect, int priority, float gain, float pitch) {
    if (!enabled() || suspended()) return false;
    const auto index = static_cast<std::size_t>(effect);
    if (index >= impl_->sounds.size() || !impl_->sounds[index].buffer || priority < 1 ||
        !std::isfinite(gain) || gain <= 0 || !std::isfinite(pitch) || pitch < .5f || pitch > 2) return false;
    auto found = std::find_if(impl_->zombies.begin(), impl_->zombies.end(), [&](const auto& voice) {
        return voice.zombie == id;
    });
    if (found == impl_->zombies.end()) return false;
    if (sourceState(found->source) == AL_PLAYING && priority <= found->priority) return false;
    alSourceStop(found->source);
    alSourcei(found->source, AL_BUFFER, static_cast<ALint>(impl_->sounds[index].buffer));
    alSourcei(found->source, AL_LOOPING, AL_FALSE);
    alSourcef(found->source, AL_GAIN, std::min(gain, 1.f));
    alSourcef(found->source, AL_PITCH, pitch);
    alSourcePlay(found->source);
    found->priority = priority;
    return true;
}

void AudioSystem::update() {
    if (!enabled() || suspended()) return;
    if (impl_->impacts) impl_->impacts->service();
    const auto service = [](auto& stream) {
        if (!stream) return;
        try { stream->update(); }
        catch (const std::exception& error) {
            std::cerr << "Audio stream stopped: " << error.what() << '\n';
            stream.reset();
        }
    };
    service(impl_->wind);
    service(impl_->rain);
    if (impl_->thunder && impl_->thunder->active())
        impl_->thunder->update(ThunderAudio::Clock::now());
    try { checkAudio("Update audio"); }
    catch (const std::exception& error) {
        std::cerr << "Audio disabled: " << error.what() << '\n';
        impl_.reset();
    }
}

AudioStats AudioSystem::stats() const {
    AudioStats result;
    if (!enabled()) return result;
    if (impl_->impacts) {
        const auto impacts = impl_->impacts->stats();
        result.impactBuffers = impacts.cached;
        result.impactGenerations = impacts.generated;
        result.impactCacheHits = impacts.cacheHits;
        result.impactFallbacks = impacts.fallbacks;
        result.impactMaxGenerationMs = impacts.maxGenerationMs;
    }
    for (const auto& voice : impl_->effects) if (sourceState(voice.source) == AL_PLAYING) ++result.effects;
    for (const auto& voice : impl_->zombies) {
        if (!voice.zombie) continue;
        result.zombieEmitters.push_back(*voice.zombie);
        if (sourceState(voice.source) == AL_PLAYING) result.zombies.push_back(*voice.zombie);
    }
    if (impl_->radio) result.playingRadios = impl_->radio->playing();
    for (const auto& voice : impl_->horns)
        if (voice.car && sourceState(voice.source) == AL_PLAYING) ++result.playingHorns;
    for (const auto& voice : impl_->sprays)
        if (voice.player && sourceState(voice.source)==AL_PLAYING) ++result.playingSprays;
    if (impl_->wind) alGetSourcef(impl_->wind->source, AL_GAIN, &result.windGain);
    for (const auto* stream : std::array<const Impl::Stream*, 2>{impl_->wind.get(), impl_->rain.get()}) {
        if (!stream) continue;
        ALint queued = 0;
        alGetSourcei(stream->source, AL_BUFFERS_QUEUED, &queued);
        result.streamBuffers += static_cast<std::size_t>(queued);
        if (sourceState(stream->source) == AL_PLAYING) ++result.playingStreams;
        result.streamFramesRead += stream->framesRead;
    }
    return result;
}

} // namespace viewer
