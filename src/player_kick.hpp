#pragma once

#include "acoustics.hpp"
#include "player_locomotion.hpp"
#include <glm/vec3.hpp>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace viewer {
struct FPSState;
struct ZombieLayer;

inline constexpr float kickImpactSeconds = .25f, kickDurationSeconds = .65f;
inline constexpr double kickCooldownSeconds = 1.;
struct KickPose {
    float elapsed = -1;
    bool right = true;
    float height = 0; // -1 stomp, 0 waist push, +1 head snap.
    float yawDegrees = -90; // World heading captured at windup, including strain.
    bool active() const { return elapsed >= 0 && elapsed < kickDurationSeconds; }
    KickPose advanced(double seconds) const {
        if (!active()) return {};
        auto next = *this;
        next.elapsed += float(seconds);
        return next;
    }
};
struct KickProfile {
    bool right;
    float stamina, damage, pushMeters;
};
KickProfile kickProfile(const FPSState& player);
const char* kickPrompt(const FPSState& player, bool coolingDown);

struct KickContact {
    glm::vec3 point;
    bool hit;
    ImpactSound impact() const { return {point, AcousticMaterial::soft, false, .62f, .18f, 1.12f, .74f}; }
};

// The weapon trigger owns the cooldown. Only an accepted press spends stamina.
class PlayerKick {
public:
    // The shared clips must outlive the windup. Ground is borrowed for this step.
    template<class Movement>
    bool start(Movement& movement, const FPSState& player, double now, float pitchDegrees,
               const PlayerGaits& clips, PlayerGround ground) {
        if (!begin(player, now, pitchDegrees, clips, ground)) return false;
        movement.spendCombatStamina(profile_.stamina);
        return true;
    }
    void cancel() { started_.reset(); motion_.reset(); }
    KickPose pose(double now) const;
    std::uint64_t hitEvents() const { return hits_; }
    // Trace the extension, then resolve one hit against the current targets at impact.
    std::optional<KickContact> update(double now, const FPSState& player, PlayerGround ground,
                                      ZombieLayer* zombies, double animationSeconds, std::uint32_t attacker = 0);
private:
    bool begin(const FPSState& player, double now, float pitchDegrees, const PlayerGaits& clips, PlayerGround ground);
    void trace(const FPSState& player, PlayerGround ground, float elapsed);
    KickProfile profile_{};
    KickPose strike_;
    std::optional<double> started_;
    std::unique_ptr<PlayerLocomotion> motion_;
    glm::vec3 previousFeet_{};
    float previousTime_ = 0;
    std::vector<PlayerFootPose> path_;
    std::uint64_t hits_ = 0;
};
} // namespace viewer
