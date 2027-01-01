#include "audio.hpp"
#include "bird_sounds.hpp"
#include "weather.hpp"
#include "camera.hpp"
#include "audio_fixture.hpp"

#include <AL/al.h>
#include <AL/alc.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
std::vector<std::size_t> ids(const viewer::AudioSystem& audio) {
    auto result = audio.stats().zombieEmitters;
    std::sort(result.begin(), result.end());
    return result;
}

void windowPlayback(viewer::AudioOptions options) {
    using namespace std::chrono_literals;
    std::atomic<bool> locked{true};
    std::atomic<int> reports{0};
    options.sessionLocked = [&] {
        const auto state = locked.load();
        ++reports;
        return state;
    };
    viewer::AudioSystem audio(options);
    const auto waitUntil = [](auto condition, const char* message) {
        const auto end = std::chrono::steady_clock::now() + 2s;
        while (!condition()) {
            require(std::chrono::steady_clock::now() < end, message);
            std::this_thread::sleep_for(10ms);
        }
    };
    waitUntil([&] { return reports > 0; }, "Missing initial lock check");
    audio.updateWindow(false);
    require(audio.suspended(), "A visible window on a locked desktop must start silent");
    locked = false;
    waitUntil([&] { audio.updateWindow(false); return !audio.suspended(); }, "Unlock did not resume audio");

    // A separate looping source measures the actual output clock shared by
    // weather and voice chat, independent of AudioSystem's reported state.
    ALuint source = 0, buffer = 0;
    alGenSources(1, &source);
    alGenBuffers(1, &buffer);
    const std::vector<std::int16_t> pcm(48000, 100);
    alBufferData(buffer, AL_FORMAT_MONO16, pcm.data(), ALsizei(pcm.size() * sizeof(pcm[0])), 48000);
    alSourcei(source, AL_BUFFER, ALint(buffer));
    alSourcei(source, AL_LOOPING, AL_TRUE);
    alSourcePlay(source);
    const auto cursor = [&] {
        ALint frames = 0;
        alGetSourcei(source, AL_SAMPLE_OFFSET, &frames);
        return frames;
    };
    waitUntil([&] { return cursor() > 0; }, "Mixer did not start");
    audio.playLocal(viewer::AudioEffect::pistol);
    locked = true;
    // No frame, focus event or app audio update while the screen locks.
    waitUntil([&] { return audio.suspended(); }, "Lock did not pause a stalled window");
    const auto pausedAt = cursor();
    audio.updateWindow(false);
    require(audio.suspended(), "Restoring the window while locked resumed playback");
    audio.updateWindow(true);
    audio.setGain(.35f);
    locked = false;
    const int afterUnlock = reports + 2;
    waitUntil([&] { audio.updateWindow(true); return reports >= afterUnlock; }, "Unlock was not observed");
    require(audio.suspended() && cursor() == pausedAt, "Unlock while minimized must leave the mixer paused");
    audio.updateWindow(false);
    require(!audio.suspended() && !audio.stats().effects, "Restore replayed stale one-shots");
    waitUntil([&] { return cursor() != pausedAt; }, "Output remained frozen after restore");
    ALfloat gain = 0;
    alGetListenerf(AL_GAIN, &gain);
    require(gain == .35f, "Resume lost the user's volume");
    audio.updateWindow(true);
    require(audio.suspended(), "Minimizing alone must pause playback");
    audio.updateWindow(false);
    require(!audio.suspended(), "Restoring an unlocked window must resume immediately");
    alDeleteSources(1, &source);
    alDeleteBuffers(1, &buffer);
    require(alGetError() == AL_NO_ERROR, "Suspension caused OpenAL errors");
}
}

int main(int argc, char** argv) {
    try {
        require(argc >= 2, "Expected scratch directory");
        for (auto effect : {viewer::AudioEffect::birdCall, viewer::AudioEffect::birdWings,
                            viewer::AudioEffect::birdPass, viewer::AudioEffect::birdImpact}) {
            const auto samples = viewer::birdSound(effect);
            const auto peak = std::max_element(samples.begin(),samples.end());
            require(samples.size() > viewer::birdSoundRate / 10 && samples.size() < viewer::birdSoundRate &&
                    samples.front() == 0 && samples.back() == 0 && *peak > 1000,
                    "Each synthesized bird cue needs audible PCM with silent boundaries");
        }
        viewer::AudioOptions options;
        options.directory = argv[1];
        options.effectVoices = 2;
        options.zombieVoices = 2;
        options.rain = true;
        options.hrtf = false;
        viewer::CarRadioMix radio;
        radio.speakers.front() = {{}, .18f, 1, true};
        if (argc == 3) {
            // A separate process with an unavailable driver exercises the real
            // device-failure path, rather than only the explicit mute switch.
            viewer::AudioSystem audio(options);
            require(!audio.enabled(), "Unavailable device must fall back to silent playback");
            audio.setGain(.5f);
            audio.setListener({}, {0, 0, -1});
            audio.playLocal(viewer::AudioEffect::pistol);
            audio.setCarRadios(radio, 0);
            require(!audio.stats().playingRadios, "No radio without a device");
            audio.setZombieEmitters({{1, {0, 0, 1}}});
            audio.update();
            require(audio.stats().effects == 0, "Disabled backend has no sources");
            return 0;
        }
        std::filesystem::create_directories(options.directory);
        const std::vector<std::int16_t> samples(48000, 300); // One-second mono fixtures.
        for (const auto* name : {"footstep", "landing", "pistol", "smg", "sniper", "shotgun", "reload", "zombie",
                                "footstep2", "footstep3", "footstep4", "zombie2", "zombie3", "huh", "intrigued",
                                "chase", "chase2", "door_latch", "door_slam", "empty_click", "reload_rifle", "reload_shotgun", "explosion",
                                "horn_car", "horn_ural", "horn_kei", "window_break"})
            writeAudioFixture(options.directory / (std::string(name) + ".wav"), 1, samples);
        writeAudioFixture(options.directory / "wind.wav", 2, std::vector<std::int16_t>(96000, 100));
        writeAudioFixture(options.directory / "rain.wav", 2, {100, -100, 200, -200});
        writeAudioFixture(options.directory / "car_radio.wav", 1, std::vector<std::int16_t>(5000, 100));
        for (const auto* material : viewer::acousticMaterialNames)
            for (const auto* surface : {"soft", "hard"})
                writeAudioFixture(options.directory / (std::string("impact_")+material+"_"+surface+".wav"), 1, samples);
        int indoorChecks = 0;
        options.rainIndoors = [&] { ++indoorChecks; return true; };
        {
            auto dry = options;
            dry.rain = false;
            viewer::AudioSystem audio(dry);
            audio.play(viewer::AudioEffect::splash, {0,0,1}, .6f);
            require(audio.stats().effects == 1, "A splash must have a generated positional sound");
            audio.update();
            require(audio.stats().playingStreams == 1 && audio.stats().windGain == 0 && indoorChecks == 0,
                    "Calm startup must keep the wind stream silent without sampling rain shelter");
            viewer::WeatherState weather;
            weather.wind = 1;
            audio.setWeather(weather);
            require(audio.stats().windGain > 0, "Windy weather did not bring up the wind loop");
            weather.wind = 0;
            weather.rain = .3f;
            audio.setWeather(weather);
            require(audio.stats().windGain == 0, "Wind hiss continued after the gust ended");
            require(audio.stats().playingStreams == 2 && indoorChecks == 1, "A shower must start sheltered rain");
            weather.rain = 1;
            audio.setWeather(weather);
            require(indoorChecks == 1 && audio.stats().streamBuffers == 2,
                    "Changing intensity must reuse the stream and indoor filter");
            audio.setWeather({});
            audio.update();
            require(audio.stats().playingStreams == 1 && audio.stats().streamBuffers == 1 && indoorChecks == 1,
                    "Clearing weather must release rain buffers and stop shelter work");
            audio.setWeather(weather);
            require(audio.stats().playingStreams == 2 && indoorChecks == 2, "Rain must resume after a dry spell");
            std::this_thread::sleep_for(std::chrono::milliseconds(650));
            const auto loops = audio.stats();
            require(loops.playingStreams == 2 && loops.streamFramesRead == 48002,
                    "Short ambience must loop without app refills, including a two-frame rain clip");
        }
        windowPlayback(options);
        // Exercise the bounded streaming fallback with recordings over 3 MiB.
        for (const auto* name : {"wind.wav", "rain.wav"})
            writeAudioFixture(options.directory / name, 2, std::vector<std::int16_t>(1600000, 100));
        indoorChecks = 0;
        {
            viewer::AudioSystem audio(options);
            require(audio.enabled(), "OpenAL null backend must initialize without hardware");
            require(indoorChecks == 1, "Rain must sample the listener's initial shelter");
            require(!audio.hrtfEnabled(), "Ordinary stereo option disables HRTF");
            viewer::Camera camera;
            camera.setPosition({12, 3, -8});
            camera.look(430, 150);
            audio.setListener(camera.position(), camera.direction());
            glm::vec3 eye;
            alGetListener3f(AL_POSITION, &eye.x, &eye.y, &eye.z);
            require(eye == camera.position(), "Listener uses the camera eye in world meters, including Z sign");
            ALfloat orientation[6]{};
            alGetListenerfv(AL_ORIENTATION, orientation);
            const glm::vec3 forward(orientation[0], orientation[1], orientation[2]);
            const glm::vec3 up(orientation[3], orientation[4], orientation[5]);
            require(glm::length(forward - camera.direction()) < 1e-5f, "Listener follows camera yaw and pitch");
            require(std::abs(glm::dot(forward, up)) < 1e-5f && std::abs(glm::length(up) - 1) < 1e-5f,
                    "Listener orientation remains orthonormal while looking up/down");
            const auto view = camera.view();
            const glm::vec3 cameraUp(view[0][1], view[1][1], view[2][1]);
            require(glm::length(cameraUp - up) < 1e-5f, "Audio up matches the rendered camera basis");
            audio.setListener({}, {0, 0, -1});
            std::vector<viewer::AudioEmitter> candidates{{1, {0, 0, 30}}, {2, {0, 0, 20}},
                                                       {3, {-5, 0, 0}}, {4, {2, 0, 0}}};
            audio.setZombieEmitters(candidates);
            require(ids(audio) == std::vector<std::size_t>({3, 4}), "Only the nearest two zombies receive voices");
            require(audio.stats().zombies.empty(), "Reserving a voice never starts a continuous loop");
            require(audio.playZombie(3, viewer::AudioEffect::zombie), "An ordinary moan plays as a one-shot");
            require(!audio.playZombie(3, viewer::AudioEffect::zombie2), "Ordinary moans do not interrupt each other");
            require(audio.playZombie(3, viewer::AudioEffect::huh, 2), "A hearing reaction interrupts an ordinary moan");
            require(!audio.playZombie(3, viewer::AudioEffect::zombie), "An ordinary moan cannot interrupt a reaction");
            require(audio.playZombie(3, viewer::AudioEffect::chase, 3), "A chase-start grunt takes priority over hearing");
            require(!audio.playZombie(1, viewer::AudioEffect::zombie), "A far unselected zombie cannot allocate another voice");
            candidates.push_back({99, {0, 0, 1}});
            candidates.push_back({99, {0, 0, 1}});
            audio.setZombieEmitters(candidates);
            require(ids(audio) == std::vector<std::size_t>({4, 99}), "A nearer zombie replaces the farthest; IDs never duplicate");
            require(audio.stats().zombies.empty(), "Replacing an emitter stops its old vocalization immediately");
            audio.setListener({0, 0, 29}, {0, 0, 1});
            audio.setZombieEmitters(candidates);
            require(ids(audio) == std::vector<std::size_t>({1, 2}), "Moving the camera reprioritizes voices");
            audio.setZombieEmitters({{1, {0, 100, 29}}, {2, {0, 0, 100}},
                                     {3, {std::numeric_limits<float>::quiet_NaN(), 0, 0}}});
            require(ids(audio).empty(), "Out-of-range and invalid voices stop; range includes height");
            std::filesystem::remove(options.directory / "footstep.wav");
            audio.play(viewer::AudioEffect::footstep, {0, 0, 29});
            require(audio.stats().effects == 1, "Preloaded effects play after their file is removed");
            audio.play(viewer::AudioEffect::punchAir, {0,0,28}, .6f);
            require(audio.stats().effects == 2, "A missed punch must have a generated positional sweep");
            for (int i = 0; i < 10; ++i) audio.playLocal(viewer::AudioEffect::pistol);
            require(audio.stats().effects == 2, "Repeated gunfire respects the fixed effect pool");
            for (const float gain : {0.f, .25f, 1.f}) {
                audio.setGain(gain);
                ALfloat actual = -1;
                alGetListenerf(AL_GAIN, &actual);
                require(actual == gain, "Live master volume must update the common OpenAL listener");
                require(audio.stats().effects == 2 && audio.stats().playingStreams == 2,
                        "Muting and changing volume must preserve active effects and ambience");
            }
            audio.setUnderwater(true);
            audio.setGain(.7f);
            ALfloat submerged = 0, surfaced = 0;
            alGetListenerf(AL_GAIN, &submerged);
            audio.setUnderwater(false);
            alGetListenerf(AL_GAIN, &surfaced);
            require(submerged > 0 && submerged < .5f && surfaced == .7f,
                    "Surfacing must restore the latest master gain");
            audio.setGain(1);
            for (const float gain : {-1.f, 1.01f, std::numeric_limits<float>::quiet_NaN()}) {
                bool rejected = false;
                try { audio.setGain(gain); } catch (const std::invalid_argument&) { rejected = true; }
                require(rejected, "Invalid master gain must be rejected");
            }
            const auto before = audio.stats();
            require(before.streamBuffers == 8 && before.streamFramesRead == 32768,
                    "Long recordings must use four 4096-frame buffers each");
            // Longer than the entire queue at 48 kHz: exercise actual OpenAL
            // consumption, complete underrun, requeue and restart without a GPU.
            std::this_thread::sleep_for(std::chrono::milliseconds(650));
            audio.update();
            const auto after = audio.stats();
            require(indoorChecks > 1, "Streaming rain must resample shelter during playback");
            require(after.streamBuffers == 8 && after.playingStreams == 2 &&
                    after.streamFramesRead > before.streamFramesRead,
                    "Ambience remains bounded and resumes after a stall");
            require(alGetError() == AL_NO_ERROR, "Playback, voice stealing and streaming produce no AL errors");
        }
        require(alcGetCurrentContext() == nullptr, "Audio destruction restores the previous context");
        {
            auto cabin = options;
            cabin.ambience = false;
            viewer::AudioSystem audio(cabin);
            require(!audio.stats().playingRadios, "Radio started before entry");
            audio.setUnderwater(true);
            viewer::HornMix horns{};
            horns[0] = {0, viewer::HornType::car, {1,0,0}, .91f, .8f};
            horns[1] = {1, viewer::HornType::ural, {-1,0,0}, 1, .9f};
            horns[2] = {2, viewer::HornType::kei, {0,0,-1}, 1, .7f};
            audio.setHorns(horns);
            std::swap(horns[0], horns[1]);
            audio.setHorns(horns);
            require(audio.stats().playingHorns == 3, "Moving horns stole voices or piled up");
            audio.setCarRadios(radio, 1);
            require(audio.stats().playingRadios == 1 && !audio.stats().playingStreams && !audio.stats().effects,
                    "Radio must leave ambience and effect voices alone");
            audio.setUnderwater(false);
            audio.setHorns({});
            require(!audio.stats().playingHorns, "Horn did not release");
            audio.setSprayers({{1,{0,0,0}},{2,{0,1,1}},{3,{0,0,70}}});
            require(audio.stats().playingSprays==2,"Only nearby nozzles should hiss");
            audio.setSprayers({{2,{0,1,2}}});
            require(audio.stats().playingSprays==1,"Released nozzle should stop independently");
            audio.setSprayers({});
            require(!audio.stats().playingSprays,"Spray hiss did not stop");
            audio.setCarRadios(radio, 1.45);
            audio.update();
            require(audio.stats().playingRadios == 1, "Repeated cabin updates accumulated sources");
            audio.setCarRadios({}, 2);
            require(!audio.stats().playingRadios, "Power off left a playing radio");
            require(alGetError() == AL_NO_ERROR, "Switching the radio caused OpenAL errors");
        }
        {
            auto title = options;
            title.effectVoices = title.zombieVoices = 0;
            viewer::AudioSystem audio(title);
            audio.setCarRadios(radio, 0);
            require(!audio.stats().playingRadios, "Title ambience must not start a car radio");
            audio.playLocal(viewer::AudioEffect::pistol);
            audio.update();
            const auto stats = audio.stats();
            require(stats.playingStreams == 2 && !stats.effects && !stats.impactBuffers && stats.zombies.empty(),
                    "The title needs weather ambience without gameplay voice pools");
        }
        require(alcGetCurrentContext() == nullptr, "Title ambience must release its context before gameplay");
        writeAudioFixture(options.directory / "footstep.wav", 1, samples);
        options.hrtf = true;
        {
            viewer::AudioSystem audio(options);
            require(audio.enabled() && audio.hrtfEnabled(), "Pinned OpenAL Soft supplies its built-in HRTF without external data");
        }
        writeAudioFixture(options.directory / "footstep.wav", 2, {100, -100});
        std::filesystem::remove(options.directory / "zombie.wav");
        std::filesystem::remove(options.directory / "wind.wav");
        std::filesystem::remove(options.directory / "car_radio.wav");
        {
            viewer::AudioSystem audio(options);
            audio.setCarRadios(radio, 0);
            require(!audio.stats().playingRadios, "Missing radio should stay silent");
            writeAudioFixture(options.directory / "car_radio.wav", 1, samples);
            audio.setCarRadios(radio, 1);
            require(!audio.stats().playingRadios, "Failed radio must not retry every frame");
            require(audio.enabled(), "Missing/unsupported assets cannot disable other playback");
            audio.playLocal(viewer::AudioEffect::footstep);
            audio.setZombieEmitters({{1, {0, 0, 1}}});
            require(audio.stats().effects == 0 && audio.stats().zombies.empty(),
                    "Invalid stereo effect and absent zombie sample are skipped independently");
            audio.playLocal(viewer::AudioEffect::pistol);
            require(audio.stats().effects == 1 && audio.stats().playingStreams == 1,
                    "Valid effects and rain still play without wind or zombie assets");
            audio.update();
            require(alGetError() == AL_NO_ERROR, "Partial asset availability produces no AL errors");
        }
        std::filesystem::remove(options.directory / "rain.wav");
        indoorChecks = 0;
        {
            viewer::AudioSystem audio(options);
            audio.update();
            require(audio.enabled() && audio.stats().playingStreams == 0 && indoorChecks == 0,
                    "Missing rain audio must not start shelter processing");
        }
        options.enabled = false;
        viewer::AudioSystem muted(options);
        muted.setGain(0);
        require(!muted.enabled() && alcGetCurrentContext() == nullptr, "Explicit mute creates no output device/context");
        std::cout << "OpenAL audio tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
