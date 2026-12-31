#pragma once
#include "scene.hpp"
#include "bullet_replication.hpp"
#include "vehicle_replication.hpp"
#include "wound_replication.hpp"
#include "dog_replication.hpp"
#include <map>
#include <deque>
#include <list>
#include <optional>

namespace multiplayer {
// Per-peer interest and bulk transfer state. Essential snapshots never carry
// palettes. Reliable transport retries each bounded in-flight pose; application
// acknowledgements prevent a slow peer from accumulating old pose versions.
class Replication {
public:
    Replication() = default;
    Replication(const Replication&) = delete;
    Replication& operator=(const Replication&) = delete;
    Replication(Replication&&) noexcept = default;
    Replication& operator=(Replication&&) noexcept = default;
    static constexpr std::size_t maxPoseTransfers = 100;
    Snapshot snapshot(Scene& scene, glm::vec3 feet, Snapshot state,
                      const std::optional<ReplicationView>& view = {},
                      const BulletHistory* history=nullptr,std::uint32_t observer=0);
    std::optional<DogFrame> nextDogs(const Scene& scene, std::uint64_t tick) const { return dogs_.nextFrame(scene.dogs,tick); }
    void dogsSent(const DogFrame& frame) { dogs_.frameSent(frame); }
    void acknowledgeSnapshot(std::uint64_t tick);
    void resetMission();
    void resetWindows() { acknowledgedWindows_=0; windowReceipts_.clear(); }
    std::optional<ZombieSetups> nextSetups(const Scene& scene) const;
    void setupsSent(const ZombieSetups& setups);
    void acknowledgeSetups(const ZombieSetupAck& ack);
    std::optional<CorpsePose> nextPose(const Scene& scene) const;
    void sent(const CorpsePose& pose);
    void acknowledge(const PoseAck& ack);
    std::size_t interestedCount() const { return interestedIds_.size(); }
    bool selectedPreviously(std::size_t id) const { return id < interested_.size() && interested_[id]; }
private:
    VehicleReplication vehicles_;
    WoundReplication contents_;
    BulletReplication bullets_;
    // A receipt confirms exactly the revision prefix sent in that snapshot.
    std::uint32_t acknowledgedPaint_=0;
    std::deque<std::pair<std::uint64_t,std::uint32_t>> paintReceipts_;
    std::uint64_t acknowledgedWindows_=0;
    std::deque<std::pair<std::uint64_t,std::uint64_t>> windowReceipts_;
    DogReplication dogs_;
    struct SetupState {
        ZombieSetup current;
        std::uint64_t acknowledged = 0, inFlight = 0, lastMotionTick = 0;
        std::uint64_t fullVersion = 1; // Latest change to fields omitted by stain-only updates.
        std::uint8_t lastMode = 0, lastPeriod = 0;
        bool sentMotion = false, queued = false;
        std::list<std::size_t>::iterator pending;
    };
    SetupState* findSetup(std::size_t id);
    // World IDs map to dense setup records, storing record index + 1 so zero
    // denotes an unseen actor. Cached records retain metadata for re-entry.
    std::vector<std::uint32_t> setupSlots_;
    std::vector<SetupState> setups_;
    std::list<std::size_t> pendingSetups_;
    std::size_t setupTransfers_ = 0;
    std::vector<std::size_t> selected_, interestedIds_, interestedCorpses_;
    // Sparse clearing visits the preceding interest list, never all world IDs.
    std::vector<std::uint8_t> interested_;
    std::map<std::size_t, std::uint64_t> acknowledged_, inFlight_;
    std::size_t nextPoseId_ = 0;
    std::uint64_t poseTick_ = 0;
    std::map<std::size_t, std::uint64_t> lastPoseTicks_;
};
} // namespace multiplayer
