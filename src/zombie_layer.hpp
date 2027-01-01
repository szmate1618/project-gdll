#pragma once

#include "animated_model.hpp"
#include "collision_world.hpp"
#include "zombie_behavior.hpp"
#include "zombie_house_investigation.hpp"
#include "zombie_spatial_index.hpp"
#include "zombie_crowd.hpp"
#include "zombie_travel.hpp"
#include "zombie_route.hpp"
#include "zombie_ragdoll.hpp"
#include "zombie_impact.hpp"
#include "melee_damage.hpp"
#include "zombie_hit.hpp"
#include "zombie_damage.hpp"
#include "zombie_dismemberment.hpp"
#include "zombie_render_updates.hpp"
#include "zombie_bounds.hpp"
#include "zombie_wounds.hpp"
#include "zombie_contents.hpp"
#include "blood_mist.hpp"
#include "blood_spurt.hpp"
#include "noise.hpp"
#include "prop_item_geometry.hpp"

#include <memory>
#include <functional>
#include <deque>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace viewer {

class PhysicsWorld;
class ZombieNavigation;
class PhysicsScene;
class DoorLayer;
class VehicleLayer;
struct HouseFloorplan;
struct ZombieAnimationBlend;

struct ZombieInstance {
    // Group the fields updateZombies reads for moving actors. The alignment below
    // keeps the first 96 bytes within two 64-byte cache lines.
    std::size_t asset = 0;
    std::uint8_t attackClip = 0; // 0 none, 1 left, 2 right; simulation-owned presentation.
    bool activeRagdoll = false; // Living attack, stagger or knockdown.
    bool walking = false;
    bool running = false; // Select the authored run clip during pursuit.
    std::uint32_t attackRevision = 0; // Distinguishes successive living physical poses on the wire.
    glm::mat4 transform{1};
    double walkSeconds = 0; // Locomotion clip time; advances only while travelling.
    // Presentation-only idle clock override in seconds; negative uses the shared render clock.
    double idleSeconds = -1;

    // Live placement until death; then frozen as the ragdoll handoff basis.
    glm::mat4 restTransform{1};
    glm::mat4 restRoot{1};

    // Last camera pose, published by rendering for exact hit/ragdoll handoff.
    // Derived display state only; the simulation remains single-threaded.
    // Keep the frame, clip and blend pointer on the line prefetched by prepareZombieDraws.
    alignas(32) mutable float displayedAnimationFrame = -1;
    mutable int displayedAnimationClip = 0; // 0 idle, 1 walk, 2 run, 3/4 left/right attack.
    mutable std::shared_ptr<const ZombieAnimationBlend> displayedAnimationBlend;
    double attackSeconds = 0; // Non-looping clip clock, independent of random idle phase.
    float phase = 0; // Fraction of the idle cycle, independent of frame rate.
    glm::mat4 chaseNormalization{1}; // Captured on activation; preserve asset scale/offset.
    // Actual world-space feet displacement per second after scene/crowd collision.
    // Carried into every physics body at death, independently of clip motion.
    glm::vec3 locomotionVelocity{0};
    // Presentation notifications only. Counters survive behavior-pool eviction;
    // timestamps let audio discard old reactions when a source enters range.
    std::uint64_t heardNoiseRevision = 0, chaseRevision = 0;
    double heardNoiseSeconds = -1, chaseSeconds = -1;
    // Presentation only. Delay restarting the walk clip after an obstruction
    // or a brief loss of pursuit, without delaying changes in physical speed.
    float blockedAnimationSeconds = 0, animationRestartSeconds = 0;
    bool ragdoll = false;
    bool removed = false; // Hidden dormant/sleeping slot or corpse tombstone; IDs stay stable.
    bool falling = false; // Living body in flight, with momentum in locomotionVelocity.
    ZombieFallPhase fallPhase = ZombieFallPhase::upright;
    std::size_t ragdollHandle = 0;
    bool physicsRagdoll = false;
    bool ragdollSleeping = false; // Replicated stop marker, including sleep-only transitions.
    bool blastRagdoll = false; // Explosion-created corpse; retained through its physics lifetime.
    bool vehicleImpactRagdoll = false; // Car knockdown; eligible for nearby 20 Hz pose updates.
    std::uint32_t bodyStains = 0; // Six 4-bit intensities, independent of geometry and health.
    int severedJoint = -1; // Index in the original asset's joint manifest; persists on corpses.
    std::uint64_t physicsPoseRevision = 0;
    std::uint64_t ragdollPoseVersion = 0;
    // Skeleton world pose captured from the displayed frame, in asset space.
    std::vector<glm::mat4> activationPose;
    // Asset-space skinning palette. After initialization, mutate through the
    // layer's owning API so bounds and persistent GPU palettes are invalidated.
    std::vector<glm::mat4> ragdollBones;
    bool hasPhysicalPose() const { return ragdoll || activeRagdoll; }
    bool downed() const { return fallPhase != ZombieFallPhase::upright; }
    bool staggered() const { return downed() || (activeRagdoll && !attackClip); }
};

struct ZombieBehaviorStats {
    std::size_t activationCandidates = 0, perceptionChecks = 0, sightRays = 0, hearingCandidates = 0;
    std::size_t attackChecks = 0, attackRays = 0;
};
struct ZombieShootingStats {
    std::size_t spatialCandidates = 0, poseSamples = 0, headVertices = 0;
};

struct ZombieLayer {
    ZombieLayer();
    ~ZombieLayer();
    ZombieLayer(ZombieLayer&&) noexcept;
    ZombieLayer& operator=(ZombieLayer&&) noexcept;
    ZombieLayer(const ZombieLayer&) = delete;
    ZombieLayer& operator=(const ZombieLayer&) = delete;

    std::vector<AnimatedModel> assets;
    std::vector<ZombieDismembermentAsset> dismembermentAssets;
    std::vector<ZombieCapsuleAsset> capsuleAssets;
    // Per original asset, ordered LOD1..3; originals own gameplay/rig identity.
    std::vector<std::vector<AnimatedModel>> lodAssets;
    std::vector<ZombieInstance> instances;
    ZombieBehaviorPool behaviors;
    glm::vec3 boundsMin{0}, boundsMax{0};

    // After successful renderer construction, release baked CPU vertex frames
    // for originals, LODs and severed variants. Gameplay retains bones/weights
    // and cached extents; creating another renderer requires reloading assets.
    void releaseAnimationVertices();

    // Returns true when the nearest living zombie takes damage. Only zero HP
    // activates its ragdoll; each call represents one bullet or shotgun pellet.
    // animationSeconds is the time of the last displayed frame (before phase).
    bool shoot(glm::vec3 origin, glm::vec3 direction, double animationSeconds = 0.0,
               ShotCaliber caliber = ShotCaliber::low);
    bool shootWithOcclusion(glm::vec3 origin, glm::vec3 direction, double animationSeconds,
                            const CollisionWorld& world, ShotCaliber caliber = ShotCaliber::low);
    // Read-only narrow phase for a candidate from the renderer's existing index.
    // Explicit displayed state preserves the root and clip actually presented;
    // lazy shared geometry preparation does not create any spatial index.
    std::optional<ZombieShotTrace> traceShot(std::size_t id, const ZombieInstance& displayed,
        glm::vec3 origin, glm::vec3 direction, double seconds) const;
    // An explicit null mask means the displayed surface was intact, even if a
    // newer replicated mask has already changed the source layer.
    std::optional<ZombieShotTrace> traceShot(std::size_t id, const ZombieInstance& displayed,
        glm::vec3 origin, glm::vec3 direction, double seconds, const ZombieWound* displayedWound) const;
    // Server-owned effects for a trusted client intersection. Does not retest
    // its ray against the newer authoritative pose or current occluders.
    // An optional normalized damage override retains configured melee wound
    // effects; absent overrides keep the firearm's caliber-based damage.
    bool applyReportedShot(const ZombieHitClaim& claim, glm::vec3 origin, glm::vec3 direction,
        double seconds, const CollisionWorld& world, ShotCaliber caliber, std::uint32_t excludedMistObserver = 0,
        std::optional<float> damageOverride = std::nullopt);
    // Authoritative body contacts use uncapped impact damage and the usual
    // region multipliers. Edges and thrust points can open wounds. Only an
    // edge can request a separate joint severance during a physics swing.
    bool applyMeleeBodyHit(const ZombieHitClaim& claim, glm::vec3 point, glm::vec3 direction,
        float damage, double seconds, const CollisionWorld& world, MeleeSurface surface);
    bool applyBluntHit(const ZombieHitClaim& claim, glm::vec3 point, glm::vec3 direction,
        float damage, double seconds, const CollisionWorld& world) {
        return applyMeleeBodyHit(claim, point, direction, damage, seconds, world, MeleeSurface::Blunt);
    }
    // Finite blade queries use the same intact body surface as weapon sweeps.
    // Body hits exclude joint precedence. Joint queries also accept corpses.
    std::optional<ZombieShotTrace> traceMeleeBody(std::size_t id, glm::vec3 start, glm::vec3 end, double seconds,
        ZombieBodySurface surface = ZombieBodySurface::Intact) const;
    std::optional<ZombieJointContact> traceMeleeJoint(std::size_t id, glm::vec3 start, glm::vec3 end, double seconds) const;
    // Server-owned contact, already checked against the blade and scene by its
    // caller. Severs one joint without applying another ordinary damage hit.
    // A corpse keeps its existing rig, pose and wounds. Repeated severing fails.
    bool severJoint(std::size_t id, int joint, glm::vec3 point, glm::vec3 direction,
                    double seconds, const CollisionWorld& world);
    const ZombieDamage& damage() const { return damage_; }
    const ZombieWounds& wounds() const { return wounds_; }
    const BloodMist& bloodMist() const { return bloodMist_; }
    const BloodParticles& bloodParticles() const { return bloodParticles_; }
    const BloodSpurts& bloodSpurts() const { return bloodSpurts_; }
    void setBloodParticlesEnabled(bool enabled) { bloodParticlesEnabled_ = enabled; }
    void startBloodSpurt(const BloodSpurtStart& start, double seconds, const CollisionWorld* world);
    void updateBloodEffects(double seconds, const CollisionWorld* world = nullptr);
    void setReplicatedBloodMist(const std::vector<BloodMistBurst>& bursts, double snapshotSeconds) {
        bloodMist_.replace(bursts,snapshotSeconds);
    }
    // Sparse wounded actors only. Call before advancing the shared physics world.
    void prepareWoundPhysics(float seconds, double animationSeconds, PhysicsScene* scene = nullptr);
    // Stream contacts for living attacks and staggers. Standalone fixtures keep fallback floors.
    void prepareAttackPhysics(PhysicsScene& scene, DoorLayer* doors = nullptr);
    // Prepare shared ground/building contacts for corpses before each fixed step.
    void prepareScenePhysics(PhysicsScene& scene);
    // Living knockdowns retain their floor until recovery. Corpses are
    // checked at eviction so a sleeping body can leave with the building.
    std::vector<glm::vec3> physicsSupportPositions() const;
    // Only commit once every physical owner agrees to release this interior.
    bool releaseInterior(const HouseFloorplan& plan, const std::function<bool()>& releaseOthers = {});
    void activateInteriors(const FloorplanLayer& floors);
    std::optional<std::size_t> activeAttackOwner(b3BodyId body) const;
    std::vector<ZombieContentPose> woundContents() const;
    std::vector<ZombieContentPose> woundContents(const std::vector<std::size_t>& ids, std::size_t maxCount) const;
    std::optional<PropItemGeometry> capturePropItem(const PhysicsProp&) const;
    bool erasePropItem(const PhysicsProp&);
    void setWoundMask(std::size_t zombie, const std::vector<std::uint8_t>& mask);
    void setReplicatedWoundContents(std::vector<ZombieContentPose> poses);
    std::size_t explode(glm::vec3 origin, float radius, double animationSeconds, const CollisionWorld& world);
    const ZombieShootingStats& shootingStats() const { return shootingStats_; }
    // Silent noise at a world position, with a source level in dB at one meter.
    // Only existing listeners in the behavior pool can react.
    void makeNoise(glm::vec3 position, float decibels);
    void makeNoise(const NoiseEvent& noise);
    // Bounded presentation notifications, independent of AI noise propagation.
    // A consumer drains these; an absent consumer retains at most 256 events.
    std::vector<ZombieReactionEvent> takeReactionEvents();
    // Feet while upright, solved pelvis during a knockdown.
    glm::vec3 livingPosition(std::size_t id) const;
    // Exact 3D position query using the living-body index, independent of camera
    // visibility and behavior activation. Reuses the caller's output storage.
    void queryLivingNear(glm::vec3 center, float radius, std::vector<std::size_t>& ids);
    // Living members configured with scenario movement = "travel", including
    // arrivals and actors handed to pursuit. Horde membership survives those
    // transitions; ordinary/idle/interior zombies never acquire it.
    void queryScenarioTravelersNear(glm::vec3 center, float radius, std::vector<std::size_t>& ids);
    // All displayable actors, including loose and spring-held ragdolls. Visits
    // approximately near-to-far occupied cells and stops on false. Full bounds
    // are maintained by owning mutations, independently of camera visibility.
    void visitReplicationNear(glm::vec3 center, float radius,
                              const std::function<bool(std::size_t)>& visitor);
    // Same conservative search and rank order, exposing the current bucket
    // for per-view culling before individual actor checks.
    void visitReplicationBuckets(glm::vec3 center, float radius,
                                 const std::function<bool(const std::vector<std::size_t>&)>& visitor);
    const VisibilityBounds& replicationBounds(std::size_t id) const { return replicationWorldBounds_.at(id); }
    // Disable only for comparison/tests of the original every-step perception.
    void setPerceptionStaggering(bool enabled);
    // Disabling clears active behaviors and bypasses activation/sight/hearing
    // scans. Authored scenario routes, shooting and physics remain independent.
    void setPerceptionEnabled(bool enabled);
    bool perceptionEnabled() const { return perceptionEnabled_; }
    const ZombieBehaviorStats& behaviorStats() const { return behaviorStats_; }
    // Hits from the latest behavior update only; consume before updating again.
    const std::vector<ZombieAttackHit>& attackHits() const { return attackHits_; }
    const std::vector<NoiseEvent>& attackNoises() const { return attackNoises_; }
    const ZombieCrowdStats& crowdStats() const { return crowd_.stats(); }
    // Only cold scenario loading enables navigation. Ordinary zombies and
    // replicated clients never load a mesh or request routes.
    void enableNavigation(const std::filesystem::path& navmeshPath);
    void enableNavigation(std::unique_ptr<ZombieNavigation> navigation);
    const ZombieNavigation* navigation() const { return navigation_.get(); }
    // Cold scenario setup. Preplan every leg for each traveler.
    // Travel runs without nearby players. Perception can permanently hand an
    // actor to original behavior movement, releasing its route without a search.
    // Optional destinations retain global IDs while only travel members own
    // route/cache state. All-null input requires no navigation mesh.
    void setScenarioRoutes(const std::vector<std::optional<glm::vec3>>& destinations);
    // Population-local IDs are offset by first for reserved campaign slots.
    void setScenarioRoutes(const std::vector<std::optional<glm::vec3>>& destinations,
                           const std::vector<ZombieRouteContinuation>& continuations, std::size_t first = 0, bool append = false);
    // Fixed-roster retry after restoring original spawns, including interrupted routes.
    void restartScenarioRoutes(std::size_t first = 0);
    // Comparison/diagnostic control. Nearby and ordinary behavior actors always
    // retain full movement; switching modes discards pending traveler segments.
    void setDistantScenarioTravelEnabled(bool enabled);
    const glm::vec3* scenarioDestination(std::size_t id) const;
    bool scenarioFinished(std::size_t id) const;
    void setSleepTravel(bool enabled, const CollisionWorld& world);
    bool takeSleepTravelThreat();
    // Rebuild after external edits to instance feet or replacing a population
    // with the same size, or edits to asset rigs/clips or instance normalization.
    // Rebuilds hit geometry/corpse membership and resets enabled routes. Call after
    // initial fixture/bulk edits to ragdoll/removed flags. Ordinary locomotion
    // and the corpse owning APIs maintain these indices incrementally.
    void rebuildSpatialIndex();
    // Reserved interior slots are loaded hidden alongside the ordinary crowd.
    // Activation and sleeping preserve IDs, assets, injuries and scenario routes.
    // Spawn states are idle, hiding or midnight. A midnight wakeSeconds value
    // is an absolute SimulationClock deadline (infinity for a frozen daytime clock).
    void activateInteriorZombie(std::size_t id, const glm::mat4& placement,
                                ZombieState initialState = ZombieState::idle, double wakeSeconds = 0);
    void setInteriorSleeping(std::size_t id, bool sleeping);
    // Fresh life in a retired slot, preserving asset normalization and network revisions.
    void respawnZombie(std::size_t id, const glm::mat4& placement, float health = 1.f);
    // Borrows the streamed interior registry; neither player membership nor
    // graph lookup depends on camera visibility.
    void setHouseNavigation(const FloorplanLayer* floorplans) { houseInvestigations_.setFloorplans(floorplans); }
    // Perception/state update, followed by scene/crowd-constrained locomotion.
    // The app advances SimulationClock before calling this once per step.
    void updateBehavior(float seconds, const ZombiePlayer& player, const CollisionWorld& world,
                        double animationSeconds = 0.0);
    // Observes all players and advances each zombie exactly once.
    void updateBehaviorForPlayers(float seconds, const std::vector<ZombiePlayer>& players,
                                  const CollisionWorld& world, double animationSeconds);
    // Convenience entry point for a standard 1.8 m player; target is feet.
    void chase(float seconds, glm::vec3 target, const CollisionWorld& world,
               double animationSeconds = 0.0);
    // Attach before the first ragdoll. The app then steps the shared world and
    // calls synchronizePhysics(); standalone update() retains its own stepping.
    void attachPhysics(std::shared_ptr<PhysicsWorld> world);
    ZombieDetachedParts* detachedParts(); // Null until authoritative physics exists.
    // World Y-up meters; configure from scene.boundsMin.y - 10. Disabled until
    // configured. Any escaped ragdoll bone retires its owner; loose wound
    // contents below the same plane are removed independently.
    void setRagdollCleanupHeight(float cutoffY);
    void synchronizePhysics();
    void synchronizePhysics(std::size_t zombie);
    // One world-space impact (N s at a point in meters). Returns true if the
    // living rig takes over. Weaker contacts keep their usual push response.
    bool applyImpact(std::size_t id, const ZombieImpact& impact, double animationSeconds);
    // Current physical shapes for a second vehicle hit. No standing proxy.
    std::array<ZombieRagdollWorld::Capsule, ragdollPartCount> downedCapsules(std::size_t id) const;
    // Melee hit reactions use the physical impulse, independent of health damage.
    // Optional horizontal push travels over terrain in metres.
    bool meleeHit(std::size_t zombie, glm::vec3 impulse, glm::vec3 point, double animationSeconds,
                  std::uint32_t attacker = 0, glm::vec3 pushMeters = {}, glm::vec3 solvedImpulse = {});
    // Apply energy from solved fist contacts before transferring the net impulse.
    void punchHit(std::size_t zombie, const ZombieImpact& impact, float energyJoules, double animationSeconds);
    void translateRagdoll(std::size_t zombie, glm::vec3 displacement);
    bool knockDown(std::size_t zombie, glm::vec3 velocity, double animationSeconds);
    // Scene/crowd-constrained push; publishes spatial and render changes.
    glm::vec3 pushLiving(std::size_t zombie, glm::vec3 displacement, const CollisionWorld& world);
    void applyRagdollImpulse(std::size_t zombie, RagdollPart part, glm::vec3 impulse);
    void removeRagdoll(std::size_t zombie);
    // Externally driven rigs/tests only; physics-owned palettes use the APIs above.
    void setRagdollPalette(std::size_t zombie, std::vector<glm::mat4> palette, bool activeAttack = false);
    void update(float seconds);
    [[nodiscard]] std::size_t ragdollCount() const;
    // Dense, unordered list of stable instance IDs, including externally driven
    // corpses. Borrowed view invalidated by corpse creation/removal or rebuild.
    const std::vector<std::size_t>& ragdollIds() const { return ragdollIds_; }
    // Owning APIs notify automatically. After direct instance edits, notify the
    // ID (default also refreshes bounds), or invalidate after bulk replacement.
    void markRenderChanged(std::size_t id, bool bounds = true);
    // Only idleSeconds, walkSeconds or attackSeconds changed. A new clip,
    // phase, appearance or pose still needs markRenderChanged().
    void markAnimationClockChanged(std::size_t id);
    // Only the render transform and optionally the animation clock changed.
    // Like markRenderChanged(), refreshes replication membership.
    void markTransformChanged(std::size_t id);
    void invalidateRenderData() { renderUpdates_.invalidate(); }
    const ZombieRenderUpdates& renderUpdates() const { return renderUpdates_; }
    // Derived camera state, with a sparse registry for shots outside the baked
    // spatial envelope. Does not change simulation or replication revisions.
    void publishAnimationBlend(std::size_t id, std::shared_ptr<const ZombieAnimationBlend> blend) const;

private:
    void updateActiveAttacks(float seconds);
    void startLivingPose(std::size_t id);
    void stopLivingRig(std::size_t id);
    void advanceStaggers(float seconds, const CollisionWorld& world, double animationSeconds);
    void advanceKnockdown(std::size_t id, float seconds, const CollisionWorld& world, double animationSeconds);
    bool canStand(std::size_t id, glm::vec3 feet) const;
    void interruptForStagger(std::size_t id, std::optional<std::uint32_t> attacker, glm::vec3 impulse);
    void recordReaction(std::size_t id, double now, bool chase);
    void reactToNoise(std::size_t id, double now);
    void listenForCarRadios(const VehicleLayer& cars, double now);
    void reactToDamage(std::size_t id, glm::vec3 incomingDirection);
    bool resolveImpact(std::size_t id, const ZombieImpact& impact, double seconds, float balanceThreshold);
    std::deque<ZombieReactionEvent> reactionEvents_;
    void emitBloodParticles(const ZombieShotHit& hit, glm::vec3 point, glm::vec3 direction,
                            double seconds, const CollisionWorld* world);
    void activateRagdoll(std::size_t zombie, std::vector<glm::mat4> pose, glm::vec3 velocity, double animationSeconds,
                         int severedJoint = -1, ShotCaliber caliber = ShotCaliber::low);
    void severRagdollJoint(std::size_t id, int joint, glm::vec3 direction, ShotCaliber caliber);
    bool shootImpl(glm::vec3 origin, glm::vec3 direction, double animationSeconds,
                   const CollisionWorld* occlusion, ShotCaliber caliber);
    bool applyShotHit(const ZombieShotHit& hit, std::vector<glm::mat4> pose, glm::vec3 point,
                     glm::vec3 direction, double seconds, const CollisionWorld* world, ShotCaliber caliber,
                     std::uint32_t excludedMistObserver = 0, std::optional<float> damageOverride = std::nullopt);
    ZombieDamage damage_;
    ZombieWounds wounds_;
    BloodMist bloodMist_;
    BloodParticles bloodParticles_;
    struct BleedingCorpse {
        std::size_t id = 0;
        double start = -1, next = -1;
        BloodTrail body, limb;
        bool active = false;
    };
    std::array<BleedingCorpse, 128> bleedingCorpses_{};
    std::size_t nextCorpse_ = 0;
    void beginBleeding(std::size_t id);
    BloodSpurts bloodSpurts_;
    bool bloodParticlesEnabled_ = true;
    mutable std::vector<ZombieWoundRegions> woundGeometry_;
    std::optional<std::vector<ZombieContentPose>> replicatedWoundContents_;
    void updateBehaviorImpl(float seconds, const ZombiePlayer& player, const CollisionWorld& world,
                            double animationSeconds, const std::vector<ZombiePlayer>* players);
    void checkWindowStrike(ZombieBehavior& behavior, VehicleLayer& cars);
    // Falls outlive a movement command, behavior or shove. Only airborne IDs need a tick.
    std::vector<std::size_t> fallingIds_;
    void advanceFalls(float seconds, const CollisionWorld& world);
    void translateLiving(std::size_t id, glm::vec3 delta);
    friend class ZombieDoorCollision; // Reuse the living-body spatial index for door-local physics proxies.
    friend class ZombieMeleeQuery; // Reuse prepared anatomical surfaces for axe volume casts.
    friend class ZombiePlayerCollision; // Reuse living-body membership without a population scan.
    std::vector<ZombiePlayer> collisionPlayers_; // Current behavior-step player bodies, at most eight in multiplayer.
    struct Physics;
    std::unique_ptr<Physics> physics_;
    std::optional<float> ragdollCleanupY_;
    std::unique_ptr<ZombieNavigation> navigation_;
    struct ScenarioRoute {
        std::size_t first = 0, target = 0, last = 0; // Inclusive indices into scenarioStops_.
        ZombieRouteMode mode = ZombieRouteMode::once;
        bool reverse = false;
        bool finished = false, overridden = false;
        WalkingGroundCache groundCache;
        ContactCandidates contactCache;
        TravelerPlan travel;
    };
    // Installed in ID order as a batch. Keep the per-tick scan contiguous and
    // allocate movement caches only for travelers, including in sparse scenarios.
    std::vector<std::pair<std::size_t, ScenarioRoute>> scenarioRoutes_;
    std::vector<ZombieRouteStop> scenarioStops_;
    void clearScenarioRoutes();
    void arriveAtScenarioStop(std::size_t id, ScenarioRoute& route);
    std::size_t scenarioPopulation_ = 0;
    bool distantScenarioTravel_ = true;
    bool sleepTravel_ = false, sleepTravelThreat_ = false;
    float sleepTravelSeconds_ = 0;
    void updateScenarioRoutes(float seconds, const CollisionWorld& world, const ZombiePlayer& player,
                              const std::vector<ZombiePlayer>* players, bool advanceLooking = false);
    void abandonScenarioRoute(std::size_t id);
    ZombieRenderUpdates renderUpdates_;
    void registerRagdoll(std::size_t zombie, bool newDeath = true);
    void unregisterRagdoll(std::size_t zombie);
    void rebuildRagdollIndex();
    std::vector<std::size_t> ragdollIds_;
    std::unordered_map<std::size_t, std::size_t> ragdollSlots_;
    void ensureSpatialIndex();
    void prepareHitGeometry() const;
    void ensureHitGeometry() const;
    void updateSpatialMembership(std::size_t id);
    // Sleep travel does not track clip changes and always needs full staging.
    void publishMovement(std::size_t id, bool moved, bool rootChanged = false,
                         bool clipChanged = true, bool clockChanged = false);
    void updateReplicationMembership(std::size_t id);
    std::optional<ZombieShotHit> findShotTarget(glm::vec3 origin, glm::vec3 direction, double animationSeconds,
                                              std::vector<glm::mat4>& selectedPose);
    std::optional<ZombieShotHit> traceShotInstance(std::size_t id, const ZombieInstance& instance,
        glm::vec3 origin, glm::vec3 direction, double seconds, std::vector<glm::mat4>& pose,
        int& bone, const ZombieWound* wound, ZombieShootingStats* stats, bool includeJoints = true) const;
    std::optional<ZombieShotTrace> traceShot(std::size_t id, const ZombieInstance& displayed,
        glm::vec3 origin, glm::vec3 direction, double seconds, const ZombieWound* wound, bool includeJoints) const;
    ZombieSpatialIndex spatialIndex_;
    ZombieSpatialIndex replicationIndex_;
    std::vector<std::array<VisibilityBounds, 2>> replicationAssetBounds_;
    std::vector<VisibilityBounds> replicationWorldBounds_;
    float replicationPadding_ = 0;
    ZombieCrowd crowd_;
    ZombieHouseInvestigation houseInvestigations_;
    std::uint64_t noiseSequence_ = 0;
    double nextRadioCheckSeconds_ = 0;
    struct InteriorBehavior { ZombieState state; double wakeSeconds; };
    // Sparse policies survive behavior eviction/AI disabling and streamed sleep.
    // Erased after the first chase or midnight activation; ordinary actors need none.
    std::unordered_map<std::size_t, InteriorBehavior> interiorBehaviors_;
    ZombieBehavior& createBehavior(std::size_t id, double now);
    void wakeInteriorBehavior(ZombieBehavior& behavior, double now);
    std::vector<std::size_t> behaviorOrder_;
    mutable std::vector<ZombieHitGeometry> hitGeometry_;
    std::vector<ZombieHitBounds> shotBounds_;
    double shotPadding_ = 0;
    mutable std::unordered_set<std::size_t> displayedBlendSources_;
    ZombieShootingStats shootingStats_;
    std::vector<std::size_t> spatialCandidates_;
    std::vector<std::size_t> activationBits_;
    bool staggerPerception_ = true;
    bool perceptionEnabled_ = true;
    ZombieBehaviorStats behaviorStats_;
    std::vector<ZombieAttackHit> attackHits_;
    std::vector<NoiseEvent> attackNoises_;
};

bool hasZombieModels(const std::filesystem::path& source);

// Source is one animated glTF/GLB or a directory of individual characters.
// Character height is normalized to 1.8 m; feet use the rendered town surface.
ZombieLayer loadZombieLayer(const std::filesystem::path& source,
                           const CollisionWorld& world, const Model& scene,
                           glm::vec2 center, std::size_t count = 1000,
                           float radius = 100.0f,
                           const std::vector<glm::vec2>& boundary = {}, std::size_t dormant = 0);

// Explicit safe placements, used by scenario generation before asset loading.
ZombieLayer loadZombieLayer(const std::filesystem::path& source,
                           const std::vector<glm::mat4>& placements, bool replica = false, std::size_t dormant = 0);

} // namespace viewer
