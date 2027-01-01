#pragma once

#include "weapon_caliber.hpp"
#include <filesystem>
#include <cstdint>
#include <optional>
#include <string>
#include <glm/glm.hpp>

namespace viewer {
enum class GrenadeKind : std::uint8_t { he, molotov };
struct GrenadeConfig {
    float fuseSeconds = 3, blastRadius = 8, throwSpeed = 14;
    GrenadeKind kind = GrenadeKind::he;
};
struct WeaponConfig {
    std::string id, name, ammoType;
    double shotIntervalSeconds = 0;
    double drawTimeSeconds = 0; // Used for both putting away and drawing this weapon.
    double reloadTimeSeconds = 0; // Weapon handling only; source storage adds access time.
    bool automatic = false, hasScope = false;
    bool melee = false;
    int pellets = 1, magazineCapacity = 1, ammoPerShot = 1;
    float spreadDegrees = 0; // Cone half-angle about the camera's forward ray.
    glm::vec3 hipFireInaccuracyDegrees{0}; // Normal sigma: standing still, walking, forward running.
    float aimedInaccuracyDegrees = 0; // Standing total per-axis error, including visible sway.
    ShotCaliber caliber = ShotCaliber::low; // Base damage per bullet/pellet: low 1, high 2.
    glm::vec3 muzzlePosition{0}; // Model-local meters: X right, Y up, muzzle -Z.
    std::optional<GrenadeConfig> grenade; // A thrown body instead of hitscan.
    bool isHEGrenade() const { return grenade && grenade->kind == GrenadeKind::he; }
    bool validLoad(int rounds) const {
        return isHEGrenade() ? rounds == 1 : rounds >= 0 && rounds <= magazineCapacity;
    }
};

// Shared by combat startup and inventory item definitions. No runtime weapon state.
WeaponConfig loadWeaponConfig(const std::filesystem::path& file, const std::string& id);
} // namespace viewer
