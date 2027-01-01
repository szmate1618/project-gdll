#pragma once

#include "weapons.hpp"
#include <optional>
#include <string>

namespace viewer {
class PlayerInventory;
struct WeaponReloadPlan {
    ItemId source{};
    int rounds = 0;
    double duration = 0;
};
// Read-only eligibility/selection shared with immediate client sound prediction.
std::optional<WeaponReloadPlan> planWeaponReload(const WeaponState& weapon, const PlayerInventory& inventory);

// Lock one source and its access time. Ammo moves on completion. A grenade
// or Molotov is already a complete weapon, so only its draw takes time.
class WeaponReload {
public:
    bool begin(Weapons& weapons, const PlayerInventory& inventory, double seconds);
    int update(Weapons& weapons, PlayerInventory& inventory, double seconds);
    void cancel(Weapons& weapons);
    bool pending() const { return pending_.has_value(); }
    double remaining(double seconds) const;
    double duration() const { return pending_ ? pending_->duration : 0; }
private:
    friend class Weapons;
    void replaceThrownGrenade(Weapons& weapons, PlayerInventory& inventory, double seconds);
    struct Pending {
        std::size_t slot;
        ItemId source{};
        int rounds;
        double readyAt, duration;
    };
    std::optional<Pending> pending_;
};
} // namespace viewer
