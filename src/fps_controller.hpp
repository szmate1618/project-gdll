#pragma once

#include "player_noise.hpp"
#include "player_lean.hpp"
#include "collision_box.hpp"
#include "player_exertion.hpp"
#include "player_injury_movement.hpp"
#include "player_attributes.hpp"

#include <glm/glm.hpp>
#include <cstdint>
#include <optional>

namespace viewer {

class CollisionWorld;
class DoorLayer;
struct Contact;

// Meters and seconds, in the same Y-up space as the loaded scene and Camera.
struct FPSConfig {
    float eyeHeight = 1.70F;
    float height = 1.80F;
    float radius = 0.30F;
    float walkSpeed = 3.0F;
    float runSpeed = 6.0F;
    float gravity = 9.81F;
    float jumpVelocity = 3.8F;
    float maxSlopeDegrees = 45.0F;
    float stepHeight = 0.30F;
    float highStepHeight = .45f; // Upright, moving forward on stable footing.
    float groundSnap = 0.30F;
    float skin = 0.002F;
    static constexpr float sidewaysRadius = .23f;
    constexpr float minimumPassageWidth() const { return 2*(sidewaysRadius + skin); }
    float fixedDt = 1.0F / 120.0F;
    float terminalVelocity = 50.0F;
    float crouchHeight = 1.10F, proneHeight = .45F;
    float crouchSpeed = 1.5F, proneSpeed = .75F;
    // Prone head/torso box, independent of the upright capsule radius.
    float proneEyeHeight = .35F, proneWidth = .60F, proneLength = 1.0F;
    // Adjacent stance durations: standing/crouch, then crouch/prone, seconds.
    float crouchTransitionSeconds = .25F, proneTransitionSeconds = .50F;
    PlayerExertionConfig exertion;
};

enum class PlayerStance { Standing, Crouched, Prone };

struct FPSInput {
    float forward = 0.0F;
    float right = 0.0F;
    float yawDegrees = -90.0F;
    bool run = false;
    bool jump = false;
    bool crouch = false; // Held; airborne this tucks legs without moving eyes.
    bool toggleProne = false; // One press event, not the held key state.
    float swingMovementScale = 1; // Derived per update; scales the ordinary stance/direction speed cap.
    float lean = 0; // Held Q/E axis: -1 left, +1 right.
    float pitchDegrees = 0; // From the same camera as yaw, used while swimming.
    bool curl = false; // Held protective posture, independent of crouch and prone.
};

// One approved crossing in world metres. The ledge is the top of the
// near face, midway between the palms. Only the controller chooses a path.
struct PlayerVault {
    // Both prediction and playback derive the motion from the same route.
    enum class Style { hurdle, speed, twoHand, climb, ledge, tailgate, straddle, window };
    enum class Surface : std::uint8_t { solid, fence, wire, window, prop, vehicle };
    enum class Hands : std::uint8_t { both, left, right };
    static constexpr float hangProgress = .25f;
    glm::vec3 start{}, ledge{}, landing{};
    float progress = 0; // 0 at takeoff, 1 at touchdown.
    bool climb = false; // Pull up onto a platform or through a covered cargo gate.
    bool fromWater = false; // Start a bank climb with legs tucked.
    Surface surface = Surface::solid;
    Hands hands = Hands::both;
    bool caught = false; // A lip reached during flight, relative to the catch position.
    float effort = 0, approachSpeed = 0;
    Style style() const;
    // Horizontal travel through the obstacle, excluding any sideways alignment at takeoff.
    glm::vec3 crossingVector() const;
    bool foldsFlat() const { return style() == Style::tailgate || style() == Style::window; }
    bool fence() const { return surface == Surface::fence || surface == Surface::wire; }
    bool hanging() const { return progress == hangProgress && style() == Style::ledge; }
    bool valid() const;
};

// Seconds, except for stepLift, the remaining eye rise in metres. Timers run
// on the same fixed steps as movement, including during prediction replay.
struct TraversalState {
    static constexpr float grace = .12f, buffer = .15f;
    float coyote = 0, jumpBuffer = 0, grabDelay = 0, landingBrace = 0, stepLift = 0;
    bool sideways = false;
    bool valid() const {
        return coyote >= 0 && coyote <= grace && jumpBuffer >= 0 && jumpBuffer <= buffer &&
            grabDelay >= 0 && grabDelay <= .5f && landingBrace >= 0 && landingBrace <= .28f &&
            stepLift >= 0 && stepLift <= .46f;
    }
};

struct PlayerWater {
    static constexpr float mouthBelowEye = .09f;
    static constexpr float fullBreath = 25.f; // Resting seconds.
    float breath = fullBreath;
    float distress = 0; // Seconds toward the next oxygen deprivation damage event.
    bool swimming = false;

    bool valid() const {
        return breath >= 0 && breath <= fullBreath && distress >= 0 && distress < 1;
    }
};

// Complete movement state for network reconciliation; positions denote feet.
struct FPSState {
    glm::vec3 feet{0}, groundNormal{0, 1, 0};
    float verticalVelocity = 0;
    double accumulator = 0;
    PlayerStance stance = PlayerStance::Standing, takeoffStance = PlayerStance::Standing;
    bool grounded = false, jumpHeld = false, jumpQueued = false;
    bool proneRequested = false, proneQueued = false;
    float bodyYawDegrees = -90; // Collision orientation can lag view yaw near obstacles.
    float posture = 0; // Continuous pose: 0 standing, 1 crouched, 2 prone.
    glm::vec2 horizontalVelocity{0}; // World X/Z, m/s, including motion from a vehicle.
    PlayerExertion exertion;
    glm::vec2 movementIntent{0}; // Previous world X/Z input direction, before fatigue.
    PlayerInjuryMovement injuryMovement; // Derived from authoritative health, independent of exertion.
    PlayerAttributes attributes; // Authoritative capabilities required for deterministic replay.
    float equipmentMassKg = 0; // Server-owned inventory total, retained for movement replay.
    float lean = 0; // Collision-limited upper body pose, [-1,1].
    std::optional<PlayerVault> vault;
    float vaultRunUp = 0; // Actual uninterrupted forward running distance, capped at one metre.
    PlayerWater water;
    TraversalState traversal;
    glm::vec2 vehicleCarry{0}; // Passive part of horizontalVelocity acquired through grip, retained in flight.
};

// The strongest unsupported touchdown during a single update. Presentation
// and prediction can ignore it. Only the authority turns a landing into damage.
struct PlayerLanding {
    float speed = 0; // Downward m/s immediately before ground resolution.
    bool left = false;
};

class FPSController {
public:
    explicit FPSController(FPSConfig config = {});
    bool spawn(glm::vec3 preferredEye, const CollisionWorld& world);
    // Preserve the requested eye position and start airborne if the capsule
    // fits and a scene surface exists below. Failure leaves this player intact.
    bool startFalling(glm::vec3 eye, const CollisionWorld& world);
    void teleport(glm::vec3 feet);
    // Replayed commands restore movement without consuming the live footstep clock.
    PlayerLanding update(float dt, const FPSInput& input, const CollisionWorld& world, bool emitNoise = true);
    // Apply real impulses only on the standalone simulation or server.
    void pushObstacles(float dt, const FPSInput& input, const CollisionWorld& world, DoorLayer& doors) const;
    FPSState movementState() const;
    void restoreMovement(const FPSState& state);
    std::optional<glm::vec3> vehicleSurfaceVelocity(const CollisionWorld& world) const;
    // Search on a copy. Failed stand-up attempts must leave the live proxy intact.
    bool recoverFromFall(glm::vec3 anchor, float yaw, bool crouch, bool prone, const CollisionWorld& world);
    // Sitting has no movement/collision step but still decays load and recovers stamina.
    void restSeated(float dt, bool submerged = false);
    void updateSeated(float dt, const FPSInput& input, const CollisionWorld& world, bool submerged = false);
    void restSleeping(float dt);
    void standGuard(float dt);
    void setDayLengthSeconds(double seconds);
    [[nodiscard]] const PlayerExertion& exertion() const { return exertion_; }
    void spendCombatStamina(float amount) { exertion_.spendCombatStamina(amount); }
    void setMovementHealth(const PlayerHealth& health) { injuryMovement_ = playerInjuryMovement(health); }
    void setMovementAttributes(const PlayerAttributes& attributes);
    void setEquipmentMassKg(float kilograms);
    [[nodiscard]] const PlayerWater& water() const { return water_; }
    [[nodiscard]] bool mouthSubmerged(const CollisionWorld& world) const;
    // Fraction of base health lost during the latest update. Only authority applies it.
    [[nodiscard]] float drowningDamage() const { return drowningDamage_; }
    [[nodiscard]] float maximumStamina() const { return exertion_.maximumStamina(attributes_.baseStats()); }

    [[nodiscard]] glm::vec3 feet() const { return feet_; }
    [[nodiscard]] glm::vec3 eyePosition() const { return feet_ + glm::vec3(0, eyeHeight() - traversal_.stepLift, 0) + leanOffset(); }
    [[nodiscard]] glm::vec3 leanOffset() const { return playerLeanEyeOffset(eyeHeight(), bodyYawDegrees_, lean_); }
    [[nodiscard]] float lean() const { return lean_; }
    [[nodiscard]] float bodyHeight() const;
    [[nodiscard]] float eyeHeight() const;
    // Incoming capsule-shaped damage queries retain a valid low approximation.
    [[nodiscard]] float bodyRadius() const;
    [[nodiscard]] std::optional<CollisionBox> collisionBox() const;
    [[nodiscard]] PlayerStance stance() const { return stance_; }
    // Target speed for the active stance and input direction, before acceleration.
    [[nodiscard]] float movementSpeed(bool run = false, float forward = 1, float right = 0) const;
    [[nodiscard]] bool grounded() const { return grounded_; }
    [[nodiscard]] float verticalVelocity() const { return verticalVelocity_; }
    // World m/s for contacts and throws during the latest walking update.
    [[nodiscard]] glm::vec3 solvedVelocity() const { return solvedVelocity_; }
    [[nodiscard]] glm::vec3 groundNormal() const { return groundNormal_; }
    [[nodiscard]] const FPSConfig& config() const { return config_; }
    // Noise events produced during the latest update; never plays audio.
    [[nodiscard]] const std::vector<NoiseEvent>& noises() const { return noises_; }

private:
    void step(float dt, const FPSInput& input, const CollisionWorld& world, bool jump, PlayerLanding& landing);
    bool resolve(const CollisionWorld& world, bool horizontal, glm::vec3 previous);
    bool embeddedInGeometry(const CollisionWorld& world) const;
    bool recoverOverlap(const CollisionWorld& world, bool inPlaceOnly = false);
    bool snapToGround(const CollisionWorld& world, float distance);
    bool tryStep(glm::vec3 previous, glm::vec3 requested, const CollisionWorld& world, bool highStep);
    bool adaptToPassage(const FPSInput& input, const CollisionWorld& world);
    std::optional<PlayerVault> planVault(const FPSInput& input, const CollisionWorld& world,
                                         float jumpVelocity, bool allowClimb, bool airborne = false) const;
    bool advanceVault(float dt, const CollisionWorld& world, const FPSInput& input, bool jump);
    bool vaultClear(const PlayerVault& path, const CollisionWorld& world) const;
    bool vaultPoseClear(const CollisionWorld& world, glm::vec3 feet, float posture) const;
    void turnBody(float yawDegrees, const CollisionWorld& world);
    [[nodiscard]] float proneWidth(const PlayerVault* plan = nullptr) const;
    [[nodiscard]] CollisionBox proneBox(glm::vec3 feet, float yawDegrees, float posture,
                                        const PlayerVault* plan = nullptr) const;
    [[nodiscard]] std::vector<Contact> contactsAt(glm::vec3 feet, float posture,
        const CollisionWorld& world, float skin = 0) const;
    [[nodiscard]] std::optional<std::pair<float, glm::vec3>> proneSupport(
        glm::vec3 feet, float posture, const CollisionWorld& world, float minY, float maxY) const;
    [[nodiscard]] bool walkable(glm::vec3 normal) const;
    [[nodiscard]] float stanceHeight(PlayerStance stance) const;
    [[nodiscard]] float postureHeight(float posture) const;
    [[nodiscard]] float postureEyeHeight(float posture, float yawDegrees) const;
    [[nodiscard]] glm::vec2 groundSlope() const;
    bool changePosture(float posture, const CollisionWorld& world);
    void updateStance(float dt, bool crouch, const CollisionWorld& world);
    void updateHorizontalMovement(float dt, const FPSInput& input, float wading, glm::vec2 current,
                                  std::optional<glm::vec3> deck);
    glm::vec2 steer(glm::vec2 motion, float dt, const FPSInput& input, float wading, glm::vec2 current);
    void swim(float dt, const FPSInput& input, float surface, glm::vec2 current);
    void breathe(float dt, bool submerged, bool effort);
    float baseMovementSpeed(bool run, float forward, float right) const;

    FPSConfig config_;
    glm::vec3 feet_{0.0F};
    glm::vec3 groundNormal_{0.0F, 1.0F, 0.0F};
    float verticalVelocity_ = 0.0F;
    glm::vec2 horizontalVelocity_{0};
    glm::vec2 vehicleCarry_{0};
    glm::vec3 solvedVelocity_{0};
    PlayerExertion exertion_;
    PlayerWater water_;
    float drowningDamage_ = 0;
    PlayerInjuryMovement injuryMovement_;
    PlayerAttributes attributes_;
    float equipmentMassKg_ = 0;
    glm::vec2 movementIntent_{0};
    double accumulator_ = 0.0;
    bool grounded_ = false;
    bool jumpHeld_ = false;
    bool jumpQueued_ = false;
    PlayerStance stance_ = PlayerStance::Standing;
    PlayerStance takeoffStance_ = PlayerStance::Standing; // A leg tuck preserves airborne movement speed.
    bool proneRequested_ = false, proneQueued_ = false;
    float bodyYawDegrees_ = -90;
    float posture_ = 0;
    float lean_ = 0;
    std::optional<PlayerVault> vault_;
    float vaultRunUp_ = 0;
    TraversalState traversal_;
    PlayerNoiseEmitter noiseEmitter_;
    std::vector<NoiseEvent> noises_;
};

}  // namespace viewer
