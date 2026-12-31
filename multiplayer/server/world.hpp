#pragma once
#include "scene.hpp"
#include "punch_history.hpp"
#include "interior_objects.hpp"
#include "physics_scene.hpp"
#include "stake_projectiles.hpp"
#include "player_interaction.hpp"
#include "context_action.hpp"
#include "hand_inventory.hpp"
#include "weapons.hpp"
#include "weapon_switch.hpp"
#include "weapon_reload.hpp"
#include "inventory/inventory_drag.hpp"
#include "zombie_door_collision.hpp"
#include "player_house.hpp"
#include "replication.hpp"
#include "vehicle_seats.hpp"
#include "race_session.hpp"
#include "arena_session.hpp"
#include "campaign_session.hpp"
#include "campaign_trace.hpp"
#include "birds.hpp"
#include "sounds.hpp"
#include "player_body.hpp"
#include "operator_bodies.hpp"
#include "player_vitals.hpp"
#include "melee_combat.hpp"
#include "sword_combat.hpp"
#include "axe_combat.hpp"
#include "crafted_combat.hpp"
#include "player_kick.hpp"
#include "player_fall.hpp"
#include "player_rig.hpp"
#include "vehicle_seat_fit.hpp"
#include "vehicle_zombie_collision.hpp"
#include "sleep_watch.hpp"
#include <map>
#include <deque>
#include <chrono>
#include <set>

namespace multiplayer {
struct ServerPlayer {
    ServerPlayer(const viewer::Weapons& initialWeapons, const viewer::PlayerInventory& initialInventory,
                 std::shared_ptr<viewer::PhysicsWorld> world);
    viewer::FPSController controller;
    viewer::PlayerFall fall;
    std::unique_ptr<viewer::PlayerLocomotion> gait;
    viewer::PlayerSightPoints sightPoints{};
    viewer::PlayerVitals vitals;
    viewer::CombatFeedbackState combatFeedback;
    glm::vec3 velocity{0}; // Measured over the last complete solved server tick, m/s.
    viewer::Camera camera;
    viewer::Weapons weapons;
    viewer::PlayerKick kick;
    viewer::SprayEmitter spray;
    viewer::SwordCombat swordCombat;
    viewer::AxeCombat axeCombat;
    viewer::CraftedCombat craftedCombat;
    viewer::PlayerInventory inventory;
    viewer::InventoryDrag inventoryDrag;
    viewer::HandInventory handInventory;
    std::deque<viewer::InventoryDragAction> pendingInventoryActions;
    viewer::WeaponSwitch weaponSwitch;
    viewer::WeaponReload weaponReload;
    viewer::PlayerBody body;
    viewer::PlayerInteraction interaction;
    viewer::ContextAction context;
    viewer::UndergrowthEmitter undergrowth;
    std::map<std::uint64_t, Command> pending;
    Command held;
    std::uint64_t resolved = 0, lastPacketTick = 0, shots = 0;
    std::uint64_t punchSequence = 0, punchTick = 0;
    PunchHistory punchHistory;
    Replication replication;
    std::optional<ReplicationView> replicationView;
    std::uint64_t lastViewSequence = 0;
    std::vector<SignalState> signals;
    std::uint64_t nextSignalTick = 0;
    std::optional<std::uint64_t> birdTick;
    viewer::PlayerHouseState house;
    bool started = false, triggerNeedsRelease = false, secondaryNeedsRelease = false, reloadRequested = false;
    std::uint64_t sleepDamageEvents = 0;
    std::string characterName;
    viewer::SleepGuardWatch sleepWatch;
    bool missionReady = false, deployed = true, choosingVictory = false;
    bool playing() const { return deployed && !choosingVictory; }
    std::string libraryId, operatorId;
    std::string key() const { return libraryId+":"+operatorId; }
    std::uint32_t operatorRevision = 0;
    AppearanceBytes appearance;
    bool expectsAppearance = false;
    std::optional<MissionControl> pendingDeployment;
};
struct MissionOptions {
    bool enabled = false;
    std::string title = "Scenario briefing", description = "Prepare your team, then begin the mission.";
    std::string campaignRun;
    std::filesystem::path campaignDirectory;
    bool persistentWindows = false;
    // Present only when the outdoor population depends on the briefing roster.
    std::optional<viewer::ZombieScenarioConfig> scaledScenario{};
};
class World {
public:
    explicit World(Scene& scene, MissionOptions mission = {});
    std::uint32_t join(const std::string& characterName = {}, const std::string& library = {},
                       const std::string& character = {}, bool owner = false, bool expectsAppearance = false);
    void setAppearance(std::uint32_t id, AppearanceBytes appearance);
    void closeSession();
    bool savedAndExiting() const { return savedAndExiting_; }
    void interruptConnection(std::uint32_t id);
    void leave(std::uint32_t id);
    void submit(std::uint32_t id, const Commands& commands);
    void step(std::chrono::steady_clock::time_point wallTime = std::chrono::steady_clock::now());
    Snapshot snapshot(std::uint32_t id);
    std::optional<DogFrame> nextDogs(std::uint32_t id) const;
    void dogsSent(std::uint32_t id, const DogFrame& frame);
    std::optional<CorpsePose> nextPose(std::uint32_t id) const;
    void poseSent(std::uint32_t id, const CorpsePose& pose);
    void acknowledgePose(std::uint32_t id, const PoseAck& ack);
    std::optional<ZombieSetups> nextSetups(std::uint32_t id) const;
    void setupsSent(std::uint32_t id, const ZombieSetups& setups);
    void acknowledgeSetups(std::uint32_t id, const ZombieSetupAck& ack);
    std::optional<BirdFrame> birdFrame(std::uint32_t id) const;
    void birdFrameSent(std::uint32_t id, std::uint64_t tick);
    void requestBirdCheckpoint(std::uint32_t id);
    std::uint64_t tick() const { return tick_; }
    int simulationRate() const { return sleepPlan_.state().rate(); }
    const std::map<std::uint32_t, ServerPlayer>& players() const { return players_; }
    MissionStatus missionStatus(std::uint32_t observer) const;
    void missionControl(std::uint32_t player, const MissionControl& control);
private:
    void applySleepAction(std::uint32_t id, const viewer::SleepAction& action, double now);
    void beginSleep(double now);
    void finishSleep(double now);
    void prepareMission();
    PlayerState playerPoseState(std::uint32_t id,const ServerPlayer& player) const;
    viewer::PlayerPalette advancePlayerPose(std::uint32_t id, ServerPlayer& player);
    void releaseRagdoll(std::uint32_t id,ServerPlayer& player);
    void deployOperator(std::uint32_t id, ServerPlayer& player);
    void loadOperator(ServerPlayer& player);
    void storeOperator(std::uint32_t id, ServerPlayer& player);
    void dropOperator(std::uint32_t id, ServerPlayer& player);
    void withdraw(std::uint32_t id);
    enum class FieldEnd { Pause, Retry, Victory };
    void finishField(const std::string& reason, FieldEnd end);
    CampaignCheckpoint restoreCheckpoint(const std::vector<std::uint8_t>& image) const;
    bool saveCampaign(bool advance = false);
    void resetMission();
    void restoreEnvironment();
    void updateRecall(std::chrono::steady_clock::time_point now);
    void prepareScenario();
    void deployPlayer(std::uint32_t id, ServerPlayer& player);
    void returnToBriefing(const std::string& notice);
    void updateMission();
    void emitNoise(const viewer::NoiseEvent& noise, double now);
    Scene& scene_;
    ServerBirds birds_;
    VehicleSeats vehicleSeats_;
    std::unique_ptr<RaceSession> race_;
    std::unique_ptr<ArenaSession> arena_;
    viewer::PhysicsScene physicsScene_;
    viewer::StakeProjectiles stakes_;
    viewer::InteriorObjects interiors_;
    viewer::ZombieDoorCollision zombieDoors_;
    viewer::MeleeCombat melee_;
    viewer::PlayerGaits playerGaits_;
    viewer::PlayerSeatFits seatFits_;
    viewer::VehicleZombieCollision vehicleZombies_;
    std::map<std::uint32_t, ServerPlayer> players_;
    std::uint32_t nextPlayer_ = 1;
    std::uint64_t tick_ = 0, nextMapMark_ = 1;
    std::vector<viewer::MapMark> mapMarks_;
    ServerSounds sounds_;
    BulletHistory bulletHistory_;
    viewer::SleepPlan sleepPlan_;
    std::vector<std::size_t> sleepThreatCandidates_;
    MissionOptions missionOptions_;
    bool missionRunning_ = false, missionStarted_ = false;
    bool campaignCompletionPending_ = false, savePending_ = false, saveDeferred_ = false;
    bool won_ = false, held_ = false, liveWorld_ = false;
    bool savedAndExiting_ = false;
    std::uint32_t owner_ = 0;
    CampaignCheckpoint checkpoint_;
    OperatorBodies fallen_;
    std::vector<std::uint8_t> baseline_;
    using Clock = std::chrono::steady_clock;
    std::optional<Clock::time_point> recall_;
    std::uint32_t missionRevision_ = 1;
    std::uint32_t missionAttempt_ = 0;
    std::string missionNotice_, retryHint_;
    std::optional<CampaignRun> campaignRun_;
    std::unique_ptr<CampaignSession> campaign_;
#if GD_CAMPAIGN_TRACE
    std::unique_ptr<CampaignTrace> trace_;
#endif
    std::vector<std::pair<glm::mat4,bool>> startingZombies_;
    std::vector<viewer::DogInstance> startingDogs_;
    std::vector<viewer::GroundItemPose> startingItems_;
    std::vector<viewer::VehiclePose> startingVehicles_;
};
} // namespace multiplayer
