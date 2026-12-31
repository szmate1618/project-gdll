#pragma once
#include "window_state.hpp"
#include "zombie_skeleton.hpp"
#include "zombie_impact.hpp"
#include "inventory/inventory_action.hpp"
#include "inventory/player_inventory.hpp"
#include "inventory/crafted_item.hpp"
#include "weapons.hpp"
#include "weapon_aim.hpp"
#include "spray_paint.hpp"
#include "grip_preview.hpp"
#include "player_grip.hpp"
#include "punch_samples.hpp"

#include "fps_controller.hpp"
#include "command_wheel.hpp"
#include "grenades.hpp"
#include "blood_mist.hpp"
#include "blood_spurt.hpp"
#include "sound_events.hpp"
#include "player_body_pose.hpp"
#include "player_health.hpp"
#include "player_attributes.hpp"
#include "sword_melee.hpp"
#include "player_kick.hpp"
#include "combat_camera_feedback.hpp"
#include "character_appearance_data.hpp"
#include "zombie_hit.hpp"
#include "zombie_contents.hpp"
#include "dog_state.hpp"
#include "voice_packet.hpp"
#include "sleep_plan.hpp"
#include "map_mark.hpp"
#include "liquid_effects.hpp"
#include "mission.hpp"

#include "vehicle_config.hpp"
#include "vehicle_access.hpp"
#include "vehicle_panels.hpp"
#include "procedural_race_session.hpp"
#include "boid/simulation.hpp"
#include <glm/gtc/quaternion.hpp>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>
#include <array>
#include <optional>

namespace viewer { struct PhysicalPlayerPose; }

namespace multiplayer {
constexpr float tickSeconds = 1.0f / 60;
constexpr std::size_t maxPlayers = 8, maxOutdoorZombies = 100000;
// Effective negotiated population also includes the shared 10,000 interior slots.
constexpr std::size_t maxZombies = maxOutdoorZombies + 10000, maxVisibleZombies = 10000;
constexpr std::size_t maxZombieUpdatesPerSnapshot = 1024, maxZombieSetupsPerBatch = 64;
constexpr double zombieTimeoutSeconds = 5;
constexpr std::size_t maxBoxes = 512, maxDoors = 4096, maxBones = 128;
constexpr std::size_t maxBindingLineVertices = 2048; // Complete world-space endpoint pairs.
constexpr std::size_t maxVehicles = viewer::maxVehicleInstances;
constexpr std::uint32_t noVehicle = UINT32_MAX;
constexpr std::uint8_t noVehicleSeat = UINT8_MAX;
constexpr std::size_t maxMessageBytes = 256 * 1024;
constexpr std::uint32_t protocolVersion = 144; // Persistent campaign calendar in snapshots.
constexpr std::size_t maxWoundContents = 512;
constexpr std::size_t maxTrackedContents = 2*maxWoundContents; // Also keep unconfirmed removals.
constexpr std::size_t maxPaintUpdates = 192;
constexpr std::size_t maxBulletUpdates = 16, bulletUpdateBytes = 19;
constexpr std::size_t maxWindowUpdates = 128;
constexpr std::uint64_t ragdollUpdateTicks = 3; // Uniform 20 Hz at the authoritative 60 Hz tick.
constexpr std::size_t maxFirearmHits = 64; // Matches the weapon configuration's pellet limit.
constexpr std::uint64_t signalLifetimeTicks = 6 * 60, signalCooldownTicks = 60;
constexpr std::size_t maxSignalsPerPlayer = signalLifetimeTicks / signalCooldownTicks;
constexpr std::size_t maxSignals = maxPlayers * maxSignalsPerPlayer;
constexpr std::size_t maxMapMarks = 256;
using SignalKind = viewer::SignalKind;
struct SignalState {
    std::uint32_t id = 0; // Sender; multiple signals may share this player ID.
    SignalKind kind = SignalKind::None;
    glm::vec3 position{0}; // Runtime metres, X east/Y up/Z south.
    std::uint64_t expires = 0; // Authoritative server tick.
};
constexpr std::size_t maxNetworkBirds = 4096, maxBirdCommands = 1024;
using BirdFrame = viewer::boid::Frame;
struct BirdResync {};

using ResumeToken = std::array<std::uint8_t, 16>;
struct Hello {
    std::string fingerprint;
    std::string characterName{};
    bool briefing = false;
    ResumeToken token{};
    std::uint32_t attempt = 0; // Increasing per player, so a late socket cannot replace its successor.
    ResumeToken ownerKey{}; // Supplied privately to the client that started the integrated server.
    std::string libraryId{}, operatorId{};
};
struct Welcome { std::uint32_t player = 0; ResumeToken token{}; bool acceptsReports = false; };
struct Goodbye {};
struct RequestSessionSettings {};
// Only world settings travel here. Local paths, graphics and audio stay local;
// the normal content fingerprint is still checked after the client loads.
struct SessionSettings {
    std::string sessionLevel;
    bool raceMode = false;
    bool arenaMode = false;
    bool campaignMode = false;
    std::vector<glm::vec2> raceCheckpoints; // Gate centers, runtime X/Z metres; presentation only.
    std::optional<ProceduralRaceDescriptor> proceduralRace{};
    // Authority samples once; reliable discovery sends the canonical world
    // inputs before clients build native geometry and check its fingerprint.
    std::optional<viewer::ProceduralRaceData> proceduralRaceData{};
    std::uint32_t zombieCount = 0, dogCount = 0;
    float zombieRadius = 100;
    double startHour = 12, dayLengthSeconds = 1200;
    std::optional<glm::vec2> spawn;
    glm::vec2 look{-90, 0};
    bool trees = true, forests = true, cars = true, birds = false;
    std::uint8_t vegetation = 0;
    bool explicitVegetation = false;
};
constexpr std::size_t fragmentBytes = 900;
struct Fragment {
    std::uint64_t message = 0;
    std::uint32_t totalBytes = 0;
    std::uint16_t index = 0;
    std::vector<std::uint8_t> bytes;
};
// Transport only. A single Zstandard frame restores the complete encoded Snapshot.
struct CompressedSnapshot {
    std::uint64_t referenceTick = 0; // Zero means no dictionary.
    std::vector<std::uint8_t> frame;
};
struct SnapshotResync {};
struct FirearmHit {
    std::uint8_t pellet = 0;
    viewer::ZombieHitClaim hit;
};
struct DogFirearmHit { std::uint8_t pellet = 0; std::uint16_t dog = 0; };
struct FirearmShot {
    std::uint8_t slot = 0; // Expected equipped slot; server owns its actual configuration.
    std::vector<FirearmHit> hits; // Empty reports miss actors. Authority still traces window impacts.
    bool predictedMist = false; // This input already emitted local hit mist; suppress its owner copy only.
    std::optional<glm::vec3> muzzlePosition{}; // Cosmetic world position; damage still uses the authoritative eye/ray.
    std::vector<DogFirearmHit> dogHits{};
    glm::vec2 aimOffsetDegrees{0}; // Sight sway plus one shared random sample for all pellets.
    std::uint8_t scope = 0; // 0, 1, 2 = normal, 10 degrees, 1 degree at this command.
};
struct Command {
    std::uint64_t sequence = 0;
    viewer::FPSInput movement;
    float pitch = 0;
    glm::vec2 drag{0}; // Mouse pixels accumulated during this command.
    float gripScroll = 0; // Wheel steps; positive moves the dragged object farther away. One-shot input.
    bool cancelInteraction = false, left = false, right = false, reload = false;
    bool throwHeld = false; // F-held state for physical object throws; independent of right-drag rotation.
    bool preserveEquippedSlot = false; // Movement/interaction only. Do not request a weapon change.
    bool objectHandling = false; // Temporary on-foot handling; slot remains the equipped weapon.
    bool crafting = false; // Persistent manipulation; distinct from ordinary hold-to-grab handling.
    std::optional<glm::vec3> interactionDirection{}; // Normalized world ray; authoritative eye remains server-owned.
    std::uint8_t slot = 0;
    bool contextAction = false; // One Enter press. The server resolves the seat and aim.
    bool punchWindow = false; // One press, resolved from the authoritative seat and aim.
    bool toggleRadio = false; // One press, resolved from the authoritative cabin seat.
    bool horn = false; // Held input, resolved from the authoritative driver seat.
    std::vector<viewer::InventoryDragAction> inventoryActions{};
    SignalKind signal = SignalKind::None; // One-shot, resolved with this command's aim.
    // Reports share this command's sequence and are retried/deduplicated with it.
    std::optional<FirearmShot> firearmShot;
    bool flashlight = true; // Held state; repeated commands must not toggle it again.
    std::uint64_t removeMapMark = 0; // One-shot shared deletion; zero means none.
    std::optional<viewer::SleepAction> sleepAction{};
    bool guard = false;
    std::string switchItem{}; // One confirmed item shortcut. Skills only need the slot.
    viewer::FirearmPose firearm{};
};
struct ReplicationView {
    glm::vec3 eye{0}; // Runtime X east/Y up/Z south metres.
    float yaw = -90, pitch = 0;
    float verticalFov = 60, aspect = 16.f / 9, maxDistance = 200;
};
struct Commands {
    std::vector<Command> commands;
    std::uint64_t snapshotTick = 0; // Last complete essential snapshot received.
    std::optional<ReplicationView> view{};
    std::uint32_t missionAttempt = 0; // Echo the latest snapshot, including zero before deployment.
};
struct InventoryEntryState {
    std::string id, prototype;
    std::uint32_t quantity = 0;
    viewer::ItemPlacement placement;
    std::optional<viewer::CraftedItemData> crafted{};
    std::optional<float> liquidFillLitres{};
    std::optional<viewer::ItemTagState> tagState{};
    std::optional<viewer::WeaponItem> weapon{};
};
struct InventoryShortcutState {
    std::string id, prototype;
    std::optional<viewer::CraftedItemData> crafted{};
    std::uint64_t ground = 0;
};
struct InventoryState {
    std::vector<InventoryEntryState> items;
    std::array<std::string, 10> hotbar;
    std::vector<InventoryShortcutState> shortcutItems; // Metadata only, never carried ownership.
    std::vector<viewer::ReadyAccessSlot> vacantSlots{};
};
struct GroundPanelState {
    glm::vec3 center{0};
    glm::quat rotation{1,0,0,0};
};
struct GroundItemState {
    std::uint64_t id = 0;
    std::string item, prototype;
    std::uint32_t quantity = 0, loaded = 0;
    float readyAt = 0;
    std::uint8_t slot = 255; // 255 has no combat weapon state (ammo/equipment).
    glm::vec3 center{0}, halfExtents{.1f};
    glm::quat rotation{1,0,0,0};
    std::vector<GroundPanelState> panels{}; // Empty, or 36 canonical canopy panels.
    std::optional<viewer::CraftedItemData> crafted{};
    std::optional<float> liquidFillLitres{};
    std::optional<viewer::ItemTagState> tagState{};
};
struct ArenaProgress {
    std::uint32_t wave = 0, remaining = 0;
    bool finished = false;
};
struct RaceProgress {
    std::uint32_t completedLaps = 0, totalLaps = 0, nextCheckpoint = 0, checkpointCount = 0;
    double seconds = 0;
    bool finished = false;
};
using viewer::PlayerGrip;
struct PlayerState {
    std::uint32_t id = 0;
    std::uint64_t resolved = 0;
    float health = 1.f; // Authoritative health, in [0, 1].
    viewer::FPSState movement;
    float yaw = -90, pitch = 0;
    std::uint8_t slot = 0;
    std::uint32_t loaded = 0, reserve = 0;
    std::uint64_t shots = 0;
    bool weaponCoolingDown = false;

    std::uint32_t vehicle = noVehicle;
    std::uint8_t seat = noVehicleSeat;
    viewer::PlayerBodyPose melee;
    float weaponSwitchRemaining = 0, weaponSwitchDuration = 0; // Server simulation seconds.
    float reloadRemaining = 0, reloadDuration = 0;
    std::vector<std::uint32_t> ammoQuantities{}; // Counts keyed by ammoItemIds, also while a placement is pending.
    bool inventoryDragging = false;
    std::vector<viewer::ItemPlacement> inventoryPlacements{}; // All item IDs in the same map order, when idle.
    std::optional<InventoryState> inventoryState{}; // Observer only, when no transaction is active.
    std::vector<std::string> ammoItemIds{};
    bool driving = false;
    std::optional<viewer::VehicleClimb> vehicleClimb{};
    std::optional<viewer::VehicleStrike> vehicleStrike{};
    bool flashlight = true;
    bool handInventoryActive = false;
    float handAccessRemaining = 0;
    std::uint32_t handStoreRejections = 0;
    viewer::SwordPose sword{}; // Shared swing/thrust pose for sword, axe and crafted equipment.
    float swordSampleSeconds = 0;
    std::optional<viewer::PlayerHealth> medical{}; // Observer medical records only.
    std::uint64_t damageEvents = 0; // Monotonic successful direct hits, independent of blood loss.
    bool holdingProp = false; // Allows the owner to rotate a grip without moving the local camera.
    std::optional<viewer::CraftedItemData> equippedCrafted{}; // Complete held model, independent of inventory transaction snapshots.
    std::optional<RaceProgress> race{};
    viewer::PlayerAttributes attributes{}; // Server owned; local rendering uses the observer's values.
    std::optional<ArenaProgress> arena{};
    viewer::CombatFeedbackState combatFeedback{};
    std::optional<PlayerGrip> grip{};
    std::uint64_t punchSequence = 0, punchTick = 0; // Last accepted input, even after an early contact.
    PunchSamples punchSamples{};
    viewer::KickPose kick{};
    bool spraying = false;
    std::string equippedItem{}; // Observer's exact native weapon or gripped item.
    viewer::FirearmPose firearm{};
    std::shared_ptr<const viewer::PhysicalPlayerPose> physical{};
};
struct ZombieState {
    std::uint32_t id = 0, asset = 0;
    glm::mat4 transform{1}, root{1};
    float phase = 0, walkSeconds = 0;
    bool walking = false, running = false, dead = false;
    std::vector<std::uint8_t> woundMask{};
    // The wire carries only ID, packed flags/cadence, root position/yaw and
    // walkSeconds, plus a revision and fall phase for staggers or clock/revision for attacks. Asset, phase,
    // normalization and wounds arrive via setup.
    std::uint8_t updatePeriodTicks = 3; // 3/12/60 authoritative ticks: 20/5/1 Hz.
    std::uint8_t attackClip = 0; // 0 none, 1 left, 2 right.
    float attackSeconds = 0;
    std::uint32_t activeAttackRevision = 0; // Nonzero with no clip denotes stagger or knockdown.
    viewer::ZombieFallPhase fallPhase = viewer::ZombieFallPhase::upright;
};
struct ZombieSetup {
    std::uint32_t id = 0, asset = 0;
    std::uint64_t version = 0;
    glm::mat4 normalization{1}; // Complete fixed asset-to-character affine map.
    float phase = 0;
    std::vector<std::uint8_t> woundMask{};
    std::uint32_t bodyStains = 0; // Low 24 bits, six four-bit intensities.
    bool stainsOnly = false; // Requires a previously acknowledged full setup.
};
struct ZombieSetups { std::vector<ZombieSetup> zombies; };
struct ZombieSetupReceipt { std::uint32_t id = 0; std::uint64_t version = 0; };
struct ZombieSetupAck { std::vector<ZombieSetupReceipt> zombies; };
struct RagdollJointOffset {
    std::uint8_t bone = 0;
    // Change from the authored parent-relative joint, in reference asset-space
    // millimetres. Sparse offsets preserve physics stretch and detached limbs.
    std::array<std::int32_t, 3> millimetres{};
};
struct CompactRagdollPose {
    std::vector<std::array<std::uint8_t, 3>> rotations; // XYZ Euler turns, 256 steps per revolution.
    std::vector<RagdollJointOffset> offsets; // Ascending bone IDs; omitted offsets are zero.
};
// A complete corpse or living attack pose, independent of essential state.
// Versions increase for each zombie; an acknowledgement releases a bounded
// transfer slot. Intermediate versions are coalesced while a transfer is active.
struct CorpsePose {
    std::uint32_t id = 0, asset = 0;
    std::uint64_t version = 0;
    glm::mat4 transform{1}, root{1};
    std::vector<glm::mat4> bones;
    std::int16_t severedJoint = -1;
    std::uint64_t tick = 0; // Authoritative pose time, independent of receive jitter.
    bool sleeping = false; // Final settled poses stop extrapolation immediately.
    // Wire-only alternative to bones. Expanded against the shared skeleton
    // before prediction; roots remain full precision in both encodings.
    std::optional<CompactRagdollPose> compact{};
    std::uint32_t activeAttackRevision = 0; // Zero is a corpse. Living attacks and staggers have distinct revisions.
};
struct PoseAck { std::uint32_t id = 0; std::uint64_t version = 0; };
struct DoorState {
    std::uint32_t id = 0;
    float angle = 0, maxFlexMeters = .01f;
    bool restraintBroken = false;
};
struct BoxState {
    std::uint32_t id = 0;
    glm::vec3 center{0}, halfExtents{.5f};
    glm::quat rotation{1, 0, 0, 0};
    bool removed = false;
};
struct RigidPose {
    glm::vec3 center{0};
    glm::quat rotation{1, 0, 0, 0};
};
struct VehicleState {
    std::uint32_t id = 0;
    std::uint32_t type = 0;
    RigidPose chassis;
    std::array<RigidPose, 4> wheels;
    glm::vec3 velocity{0};
    bool brakeLights = false, reverseLights = false;
    std::uint16_t damage = 0;
    float cabinFill = 0;
    bool stalled = false;
    viewer::VehiclePanels panels;
    bool radioOn = false;
    bool hornOn = false;
};
// Zombies and vehicles are partial updates to persistent replicas; absence means
// no update. Other entity lists retain their complete-snapshot semantics.
// World-space transforms applied to the player mesh in its bind pose.
struct OperatorBody {
    std::array<glm::mat4,viewer::ragdollPartCount> parts{};
    std::uint32_t appearanceId = 0;
    AppearanceBytes appearance{}; // Server only. Snapshots carry just the ID, never the texture.
};
struct Snapshot {
    std::vector<OperatorBody> fallen;
    std::uint64_t tick = 0;
    // The 60 Hz campaign calendar pauses with the field and rewinds on mission reset.
    std::optional<std::uint64_t> campaignTick;
    std::uint64_t worldTick() const { return campaignTick.value_or(tick); }
    std::vector<PlayerState> players;
    std::vector<DogState> dogs;
    std::vector<ZombieState> zombies;
    std::vector<DoorState> doors;
    std::vector<BoxState> boxes;
    std::vector<viewer::GrenadePose> grenades;
    std::vector<viewer::GrenadeExplosion> explosions;
    std::vector<viewer::MolotovImpact> molotovImpacts{};
    std::vector<viewer::ZombieContentPose> woundContents;
    std::vector<std::uint32_t> removedWoundContents;
    std::vector<viewer::BloodMistBurst> bloodMist{};
    std::vector<viewer::BloodSpurtStart> bloodSpurts{};

    std::vector<VehicleState> vehicles;
    std::vector<SignalState> signals;
    std::vector<viewer::MapMark> mapMarks;
    std::vector<SoundEvent> sounds;
    std::vector<GroundItemState> groundItems;
    viewer::SleepPlanState sleepPlan;
    std::vector<glm::vec3> bindingLines; // World metres, endpoint pairs; empty clears the replica's lines.
    std::vector<viewer::GripPreviewPose> gripPreviews{}; // Green half-opacity palm markers, world frame.
    std::vector<viewer::LiquidDropPose> liquidDrops;
    std::vector<viewer::LiquidStain> liquidStains;
    std::uint32_t missionRevision = 0, missionAttempt = 0;
    std::uint32_t paintOffset = 0; // First index in the session's append-only paint layer.
    std::vector<viewer::PaintStroke> paint{};
    std::vector<viewer::BulletHole> bulletHoles{}; // New hits and selective retries only.
    std::vector<viewer::WindowState> windows{}; // Sparse, retained until superseded or world reset.
};
using Message = std::variant<Hello, Welcome, Commands, Snapshot, Goodbye, Fragment, CorpsePose, PoseAck, BirdFrame, BirdResync,
                             ZombieSetups, ZombieSetupAck, CharacterAppearanceChunk, RequestSessionSettings, SessionSettings, DogFrame, VoicePacket, VoiceRoster,
                             MissionControl, MissionStatus, CompressedSnapshot, SnapshotResync>;
class OutgoingMessageTooLarge : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
std::vector<std::uint8_t> encode(const Message& message);
Message decode(const void* data, std::size_t bytes);
} // namespace multiplayer
