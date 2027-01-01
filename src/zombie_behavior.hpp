#pragma once
#include <array>
#include <algorithm>

#include "zombie_perception.hpp"
#include "zombie_lunge.hpp"
#include "zombie_flanking.hpp"
#include "zombie_vehicle_attack.hpp"
#include "zombie_fence_search.hpp"
#include "zombie_investigation_recovery.hpp"
#include "zombie_spatial_index.hpp"
#include "collision_world.hpp"
#include "collision_box.hpp"

#include <glm/glm.hpp>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>
#include <optional>
#include <string>
#include <string_view>

namespace viewer {

struct PlayerSightPoints;
enum class ZombieState { idle, looking, investigating, chasing, attacking, hiding, midnight, houseInvestigating, searching };
struct ZombieReactionEvent {
    std::size_t zombie = 0;
    glm::vec3 position{0};
    double seconds = 0;
    bool chase = false;
};

struct ZombieBehavior {
    // ID is the stable index in ZombieLayer::instances (never compact that list).
    std::size_t zombie = 0;
    ZombieState state = ZombieState::idle;
    double createdSeconds = 0;
    double idleSinceSeconds = 0;
    glm::vec3 target{0}; // Last seen player or investigated sound, in X-east/Y-up/Z-south meters.
    glm::vec2 targetVelocity{0}; // Last observed X/Z velocity, meters/second; never read live between sightings.
    double targetObservedSeconds = 0;
    float radioStopDistance = 0; // Metres from the car center. Zero for all other targets.
    glm::vec2 lookDirection{0, 1}; // Noise/hit source direction; zero for a hiding actor with no pending turn.
    ZombieSight sight = ZombieSight::none; // Last sight accepted for tracking. Weak glimpses do not move the goal.
    ZombieAwareness awareness{};
    ZombiePerceptionClock perception{};
    ZombiePerceptionClock attackClock{}; // 10 Hz, independent of distant sight scheduling.
    bool attackVisible = false; // Eligibility cache only; never authority for damage.
    bool holdingAttackPosition = false; // Reached 1 m; hold spacing until the target leaves 1.2 m.
    // Suspend beyond 150 m; resume within 100 m. Retain the last movement target.
    bool perceptionSuspended = false;
    std::uint32_t targetPlayer = 0; // Zero in the original single-player path.
    ZombieLunge lunge{};
    // World-space panel point held during a swing, refreshed by movement
    // between swings so the pressure stops as soon as the route clears.
    std::optional<glm::vec3> doorContact{};
    ZombieFlanking flanking{};
    ZombieVehicleApproach vehicle{};
    ZombieFenceSearch fence{};
    ZombieInvestigationRecovery investigation{};
    // Static candidates belong to sparse behavior entries, not every population
    // slot. Covered patches retain candidates; exact support and live props are
    // still queried at the attempted feet. World revisions invalidate both.
    WalkingGroundCache groundCache{};
    ContactCandidates contactCache{};
};

// Dense, unordered pool with expected O(1) membership, lookup and swap removal.
// The pool owns hearing-grid membership. Creation publishes initial feet;
// ZombieLayer publishes subsequent physical movement and bulk replacements.
class ZombieBehaviorPool {
public:
    // Returned references/pointers are invalidated by pool creation/removal.
    ZombieBehavior& create(std::size_t zombie, double now, glm::vec3 feet);
    bool remove(std::size_t zombie);
    [[nodiscard]] bool contains(std::size_t zombie) const;
    ZombieBehavior* find(std::size_t zombie);
    const ZombieBehavior* find(std::size_t zombie) const;
    const std::vector<ZombieBehavior>& entries() const { return entries_; }
    void query(glm::vec3 center, double radius, std::vector<std::size_t>& candidates) const;

private:
    friend struct ZombieLayer;
    std::vector<ZombieBehavior> entries_;
    std::unordered_map<std::size_t, std::size_t> indices_;
    ZombieSpatialIndex hearingIndex_;
};

// Player feet and body dimensions in metres. Free-fly uses a virtual body.
struct ZombiePlayer {
    glm::vec3 feet{0};
    float eyeHeight = 1.7f;
    float height = 1.8f;
    std::uint32_t id = 0;
    glm::vec3 velocity{0}; // Current solved world-space velocity, meters/second.
    float radius = .30f;
    // Borrows the player's cached ID for this update only. Copies made for
    // individual zombies must not allocate a building-name string per actor.
    std::optional<std::string_view> house = std::nullopt;
    // Prone head/torso geometry; upright targets use the dimensions above.
    std::optional<CollisionBox> collisionBox = std::nullopt;
    bool sleepGuard = false; // Automatic watch uses sight checks rather than the sleeper proximity tripwire.
    glm::vec3 leanOffset{0}; // Head position relative to neutral; hips/feet stay fixed.
    // Borrowed for this update only. Dogs and attack checks keep the controller points below.
    const PlayerSightPoints* rigSight = nullptr;
    std::optional<std::size_t> cabinCar = std::nullopt; // Occupied seat, excluding trunk and entry/exit.
    std::size_t sightPointCount() const { return glm::dot(leanOffset, leanOffset) > 1e-6f ? 4 : 3; }
    std::array<glm::vec3, 4> sightPoints() const {
        const auto eye = feet + glm::vec3(0, eyeHeight, 0);
        const auto lateral = glm::vec3(leanOffset.x, 0, leanOffset.z);
        const float length = glm::length(lateral);
        const auto outward = length > .0001f ? lateral / length : glm::vec3(0);
        const float scale = std::min(eyeHeight / 1.7f, 1.f);
        return {eye + leanOffset, feet + glm::vec3(0, height * .5f, 0), feet,
            eye + leanOffset * .67f + outward * (.18f * scale) - glm::vec3(0, .23f * scale, 0)};
    }
};

// Horizontal +Z is the character's forward direction; ignores vertical offset.
bool zombiePlayerInFov(glm::vec3 feet, glm::vec3 forward, glm::vec3 playerFeet);

} // namespace viewer
