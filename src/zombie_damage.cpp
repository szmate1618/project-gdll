#include "zombie_damage.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {

const ZombieInjury* ZombieDamage::injury(std::size_t zombie) const {
    const auto found = injuries_.find(zombie);
    return found == injuries_.end() ? nullptr : &found->second;
}

float ZombieDamage::hit(std::size_t zombie, ShotCaliber caliber, bool headshot) {
    auto& injury = injuries_.try_emplace(zombie).first->second;
    const float damage = (caliber == ShotCaliber::high ? .2f : .1f) * (headshot ? 2 : 1);
    const bool tenths = std::abs(injury.health * 10 - std::round(injury.health * 10)) < 1e-6f;
    injury.health = std::max(0.f, tenths ? std::round((injury.health - damage) * 10.f) / 10.f : injury.health - damage);
    if (injury.health < 1e-6f) injury.health = 0;
    return injury.health;
}

float ZombieDamage::hit(std::size_t zombie, float amount, bool headshot) {
    if (!std::isfinite(amount) || amount <= 0) {
        const auto* prior = injury(zombie);
        return prior ? prior->health : 1.f;
    }
    auto& injury = injuries_.try_emplace(zombie).first->second;
    const double damage = double(amount) * (headshot ? 2 : 1);
    injury.health = static_cast<float>(std::max(0.0, injury.health - damage));
    if (injury.health < 1e-6f) injury.health = 0;
    return injury.health;
}

} // namespace viewer
