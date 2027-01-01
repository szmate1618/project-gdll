#pragma once
#include "zombie_audio.hpp"
#include "audio.hpp"
#include "boid/dive_feedback.hpp"
#include "scene.hpp"
#include "snapshots.hpp"
#include "door_audio.hpp"
#include "undergrowth_audio.hpp"
#include "camera.hpp"
#include <deque>

namespace multiplayer {
// All playback stays on the window thread. No method emits gameplay/AI noise.
class ClientAudio {
public:
    explicit ClientAudio(const viewer::AudioOptions& options) : system_(options) {}
    void bird(const viewer::BirdAlert& alert) { alert.play(system_); }
    void damage(const PlayerState& before, const PlayerState& after);
    void setUnderwater(bool underwater) { system_.setUnderwater(underwater); }
    void setCarRadios(const viewer::CarRadioMix& mix, double seconds) { system_.setCarRadios(mix, seconds); }
    void setSprayers(const std::vector<viewer::AudioEmitter>& active) { system_.setSprayers(active); }
    void setHorns(const viewer::HornMix& mix) { system_.setHorns(mix); }
    void setGain(float gain) { system_.setGain(gain); }
    void setWeather(const viewer::WeatherState& weather) { system_.setWeather(weather); }
    void lightning(const viewer::LightningStrike& strike) { system_.lightning(strike); }
    bool enabled() const { return system_.enabled(); }
    bool suspended() const { return system_.suspended(); }
    void updateWindow(bool minimized) { system_.updateWindow(minimized); }
    void queueRemote(const std::vector<viewer::AudioCue>& cues);
    void playWeapon(const std::vector<viewer::AudioEffect>& sounds);
    void localMovement(const viewer::FPSController& controller, const viewer::UndergrowthMotion& before,
                       const viewer::UndergrowthIndex& shrubs, bool running, std::uint32_t self);
    void localDoor(const Command& command, const viewer::Camera& camera, const Scene& scene);
    void update(const viewer::Camera& camera, const Scene& scene, const Snapshots& snapshots,
                std::uint32_t self, float seconds, double now);
    viewer::AudioStats stats() const { return system_.stats(); }
private:
    void movementSounds(const std::vector<viewer::NoiseEvent>& noises);
    void remoteMovement(const Scene& scene, const Snapshots& snapshots, std::uint32_t self, float seconds, glm::vec3 eye);
    void zombieSounds(const Scene& scene, const Snapshots& snapshots, glm::vec3 eye, double now);
    struct RemotePlayer {
        viewer::FPSState previous;
        viewer::PlayerNoiseEmitter steps;
        viewer::UndergrowthEmitter shrubs;
        bool ready = false;
    };
    struct Reaction { glm::vec3 position; double expires; };
    viewer::AudioSystem system_;
    viewer::UndergrowthEmitter localShrubs_;
    viewer::DoorAudioTracker doors_;
    viewer::ZombieAudioScheduler zombies_;
    std::map<std::uint32_t, RemotePlayer> players_;
    std::map<std::size_t, Reaction> reactions_;
    std::deque<viewer::AudioCue> pending_;
    std::vector<std::uint32_t> sampledZombies_;
    std::uint32_t random_ = 0x62756473, localPlayer_ = 0;
    std::size_t step_ = 0;
    double nextSample_ = 0;
    bool doorHeld_ = false;
};
} // namespace multiplayer
