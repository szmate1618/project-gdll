#pragma once
#include <map>
#include "scene.hpp"
#include "ragdoll_playback.hpp"
#include "vehicle_playback.hpp"
#include "player_playback.hpp"
#include "zombie_prediction.hpp"
#include "zombie_presentation_clock.hpp"
#include "dog_playback.hpp"
#include "blood_playback.hpp"
#include "fire_effects.hpp"
#include <deque>
#include <memory>

namespace multiplayer {
class Snapshots {
public:
    void resetConnection(Scene& scene);
    bool push(Snapshot snapshot, double receivedSeconds, double transitSeconds = 0);
    void pushDogs(const DogFrame& frame, double received) {
        if (frame.tick >= earliestPoseTick_) dogs_.push(frame.tick, frame.dogs, received);
    }
    void pushSetups(Scene& scene, const ZombieSetups& setups);
    void pushPose(const Scene& scene, const CorpsePose& pose, double receivedSeconds, double transitSeconds = 0);
    viewer::BulletHoles& bulletHoles() { return paint_.bullets; }
    const viewer::PaintLayer& paint() const { return paint_; }
    const Snapshot& latest() const { return frames_.back(); }
    const std::vector<OperatorBody>& fallen() const {
        static const std::vector<OperatorBody> none;
        return frames_.empty() ? none : frames_.back().fallen;
    }
    bool empty() const { return frames_.empty(); }
    void apply(Scene& scene, double now);
    // Returns true when the latest owner snapshot replaced the full inventory.
    // Local moves stay pending until the HUD is idle and the server acknowledged them.
    bool applyOwnerInventory(Scene& scene, const PlayerState& owner, viewer::PlayerInventory& inventory,
                             viewer::Weapons& weapons, bool localIdle, bool& layoutChanged) const;
    const std::vector<PlayerState>& players() const { return playerPlayback_.players(); }
    double playerSeconds() const { return playerPlayback_.seconds(); }
    const std::vector<viewer::GrenadePose>& grenades() const { return grenades_; }
    std::vector<viewer::MuzzleFlashLight> explosionLights(double now) const;
    std::vector<viewer::GrenadeExplosion> explosions(double now) const;
    const viewer::FireEffects& fireEffects() const { return fire_; }
    double animationSeconds() const { return renderTick_ / 60; }
    // Calendar and weather at the same buffered instant as the rendered scene.
    double worldSeconds() const { return worldTick_ / 60; }
    // Unbuffered server time used by the vehicles and the FM broadcast.
    double estimatedServerSeconds(double now) const;
    // Stable IDs in ascending order, including entries waiting for their first
    // complete setup/physics pose. Membership is bounded independently of the
    // authoritative population and is refreshed by ordinary motion samples.
    const std::vector<std::uint32_t>& trackedZombieIds() const { return trackedZombieIds_; }
private:
    struct ZombieReplica {
        std::optional<ZombieSetup> setup;
        RagdollPlayback poses;
        ZombiePrediction motion;
        double received = 0;
        std::uint64_t appliedSetupVersion = 0, appliedPoseRevision = 0;
        std::uint64_t lastLivingTick = 0; // Reject corpse palettes from a previous arena life.
        bool tracked = false;
    };
    ZombieReplica& zombie(std::uint32_t id);
    void trackZombies(const Snapshot& snapshot, double receivedSeconds);
    void applyZombies(Scene& scene, double now, double estimatedServerTick);
    void forgetZombie(std::uint32_t id);
    std::deque<Snapshot> frames_;
    std::uint64_t earliestPoseTick_ = 0; // First possible tick after the previous attempt.
    PlayerPlayback playerPlayback_;
    std::vector<viewer::GrenadePose> grenades_;
    VehiclePlayback vehicles_;
    std::map<std::uint32_t,viewer::ZombieContentPose> woundContents_;
    bool resetWindows_=false;
    viewer::PaintLayer paint_;
    std::map<std::uint32_t,viewer::WindowState> pendingWindows_;
    DogPlayback dogs_;
    BloodPlayback blood_;
    viewer::FireEffects fire_;
    ZombiePresentationClock zombieClock_;
    double received_ = 0, renderTick_ = 0, worldTick_ = 0, propRenderTick_ = 0, transitSeconds_ = 0;
    // Direct stable-ID lookup lives on the heap. Replica payloads are allocated
    // lazily; frame work visits only the sorted, bounded tracked-ID list.
    std::vector<std::unique_ptr<ZombieReplica>> zombies_;
    std::vector<std::uint32_t> trackedZombieIds_, hiddenZombieIds_, publishZombieIds_;
};
} // namespace multiplayer
