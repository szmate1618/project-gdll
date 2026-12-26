#pragma once

#include "acoustics.hpp"
#include <glm/vec3.hpp>
#include <cstdint>
#include <optional>

namespace viewer {
struct FPSState;
struct ZombieLayer;
class CollisionWorld;

inline constexpr float kickImpactSeconds = .25f, kickDurationSeconds = .65f;
inline constexpr double kickCooldownSeconds = 1.;
struct KickPose {
    float elapsed = -1;
    bool right = true;
    bool active() const { return elapsed >= 0 && elapsed < kickDurationSeconds; }
    KickPose advanced(double seconds) const {
        return active() ? KickPose{elapsed + float(seconds), right} : KickPose{};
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
    template<class Movement>
    bool start(Movement& movement, const FPSState& player, double now) {
        if (!begin(player, now)) return false;
        movement.spendCombatStamina(profile_.stamina);
        return true;
    }
    void cancel() { started_.reset(); }
    KickPose pose(double now) const;
    std::uint64_t hitEvents() const { return hits_; }
    // Sample the current positions at extension, once per kick, even across a skipped tick.
    std::optional<KickContact> update(double now, const FPSState& player, const CollisionWorld& scene,
                                      ZombieLayer* zombies, double animationSeconds, std::uint32_t attacker = 0);
private:
    bool begin(const FPSState& player, double now);
    KickProfile profile_{};
    float yawError_ = 0;
    std::optional<double> started_;
    bool resolved_ = false;
    std::uint64_t hits_ = 0;
};
} // namespace viewer
