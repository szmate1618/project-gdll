#pragma once

#include "audio.hpp"
#include "boid/dive_feedback.hpp"
#include "door_audio.hpp"
#include "zombie_audio.hpp"
#include "undergrowth_audio.hpp"

namespace viewer {
class CameraRig;
class DoorLayer;
struct ZombieLayer;

// Routes gameplay actions to playback. Owns no AI state and never emits AI noise.
class SceneAudio {
public:
    explicit SceneAudio(const AudioOptions& options) : audio_(options) {}
    void update(const CameraRig& rig, ZombieLayer* zombies, float seconds, const DoorLayer* doors = nullptr);
    void shot(std::size_t weaponSlot);
    void bird(const BirdAlert& alert) { alert.play(audio_); }
    void birdImpact() { audio_.playLocal(AudioEffect::birdImpact, .7f); }
    void rustle(const UndergrowthEvent& event) { playUndergrowth(audio_, event); }
    void explosion(glm::vec3 position) { audio_.play(AudioEffect::explosion, position, 1.0f); }
    void impact(const ImpactSound& sound) { audio_.impact(sound); }
    void punchMiss(glm::vec3 position) { audio_.play(AudioEffect::punchAir, position, .6f); }
    void reload(std::size_t weaponSlot = 0);
    void emptyClick() { audio_.playLocal(AudioEffect::emptyClick, 1.0f); }
    void grabDoor(const DoorLayer& doors, std::size_t id);
    void setUnderwater(bool underwater) { audio_.setUnderwater(underwater); }
    bool enabled() const { return audio_.enabled(); }
    void updateWindow(bool minimized) { audio_.updateWindow(minimized); }
    void setCarRadios(const CarRadioMix& mix, double seconds) { audio_.setCarRadios(mix, seconds); }
    void setSprayers(const std::vector<AudioEmitter>& active) { audio_.setSprayers(active); }
    void setHorns(const HornMix& mix) { audio_.setHorns(mix); }
    void setGain(float gain) { audio_.setGain(gain); }
    void setWeather(const WeatherState& weather) { audio_.setWeather(weather); }
    void lightning(const LightningStrike& strike) { audio_.lightning(strike); }
    void service() { audio_.update(); }
    AudioStats stats() const { return audio_.stats(); }

private:
    AudioSystem audio_;
    std::vector<std::size_t> nearbyZombies_;
    std::vector<AudioEmitter> emitters_;
    std::vector<ZombieAudioSample> zombieSamples_;
    ZombieAudioScheduler zombieScheduler_;
    ZombieLayer* zombieLayer_ = nullptr; // Identity only; never dereferenced after update.
    DoorAudioTracker doorTracker_;
    float queryRemaining_ = 0;
    std::size_t footstep_ = 0;
};
} // namespace viewer
