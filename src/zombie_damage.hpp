#pragma once

#include "weapon_caliber.hpp"

#include <cstddef>
#include <unordered_map>

namespace viewer {

struct AnimatedModel;

enum class ZombieDamageRegion { torso, head, limb };

// Mapped bone ancestry includes hands, fingers, feet and toes. Explicit head
// contacts retain their multiplier on custom rigs; unmapped contacts use torso.
ZombieDamageRegion zombieDamageRegion(const AnimatedModel& asset, int bone, bool headshot = false);

struct ZombieInjury {
    float health = 1.f;
};

// Sparse injury records owned by one population. Keys are stable instance IDs;
// rebuilding spatial/render indexes must not reset existing injuries.
class ZombieDamage {
public:
    const ZombieInjury* injury(std::size_t zombie) const;
    // Creates the first record at full health (1.0), then applies this individual hit.
    // Returns remaining health, clamped to zero. Headshots double base damage.
    float hit(std::size_t zombie, ShotCaliber caliber, bool headshot);
    // Head/torso/limb health multipliers are 2, 1 and 0.5 for every damage source.
    float hit(std::size_t zombie, ShotCaliber caliber, ZombieDamageRegion region);
    // Continuous normalized damage, preserving light impacts below one tenth.
    // Zero, negative and nonfinite amounts leave health and sparse records intact.
    float hit(std::size_t zombie, float amount, bool headshot = false);
    float hit(std::size_t zombie, float amount, ZombieDamageRegion region);
    void remove(std::size_t zombie) { injuries_.erase(zombie); }

private:
    std::unordered_map<std::size_t, ZombieInjury> injuries_;
};

} // namespace viewer
