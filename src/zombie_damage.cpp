#include "zombie_damage.hpp"
#include "animated_model.hpp"

#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
float damageMultiplier(ZombieDamageRegion region) {
    switch (region) {
    case ZombieDamageRegion::head: return 2;
    case ZombieDamageRegion::limb: return .5f;
    default: return 1;
    }
}
}

ZombieDamageRegion zombieDamageRegion(const AnimatedModel& asset, int bone, bool headshot) {
    if (headshot) return ZombieDamageRegion::head;
    for (std::size_t depth = 0; bone >= 0 && std::size_t(bone) < asset.skeleton.size() &&
         depth < asset.skeleton.size(); ++depth) {
        for (std::size_t part = 0; part < asset.ragdollBones.size(); ++part) {
            if (asset.ragdollBones[part] != bone) continue;
            switch (static_cast<RagdollPart>(part)) {
            case RagdollPart::head: return ZombieDamageRegion::head;
            case RagdollPart::upperArmLeft:
            case RagdollPart::lowerArmLeft:
            case RagdollPart::upperArmRight:
            case RagdollPart::lowerArmRight:
            case RagdollPart::upperLegLeft:
            case RagdollPart::lowerLegLeft:
            case RagdollPart::upperLegRight:
            case RagdollPart::lowerLegRight: return ZombieDamageRegion::limb;
            default: return ZombieDamageRegion::torso;
            }
        }
        bone = asset.skeleton[std::size_t(bone)].parent;
    }
    return ZombieDamageRegion::torso;
}

const ZombieInjury* ZombieDamage::injury(std::size_t zombie) const {
    const auto found = injuries_.find(zombie);
    return found == injuries_.end() ? nullptr : &found->second;
}

float ZombieDamage::hit(std::size_t zombie, ShotCaliber caliber, bool headshot) {
    return hit(zombie, caliber, headshot ? ZombieDamageRegion::head : ZombieDamageRegion::torso);
}

float ZombieDamage::hit(std::size_t zombie, ShotCaliber caliber, ZombieDamageRegion region) {
    auto& injury = injuries_.try_emplace(zombie).first->second;
    const float damage = (caliber == ShotCaliber::high ? .2f : .1f) * damageMultiplier(region);
    // Keep exact caliber increments without rounding away 5% limb hits or
    // discarding pre-existing fractional melee injuries.
    const bool twentieths = std::abs(injury.health * 20 - std::round(injury.health * 20)) < 1e-6f;
    const double remaining = double(injury.health) - damage;
    injury.health = static_cast<float>(std::max(0.0, twentieths ? std::round(remaining * 20) / 20 : remaining));
    if (injury.health < 1e-6f) injury.health = 0;
    return injury.health;
}

float ZombieDamage::hit(std::size_t zombie, float amount, bool headshot) {
    return hit(zombie, amount, headshot ? ZombieDamageRegion::head : ZombieDamageRegion::torso);
}

float ZombieDamage::hit(std::size_t zombie, float amount, ZombieDamageRegion region) {
    if (!std::isfinite(amount) || amount <= 0) {
        const auto* prior = injury(zombie);
        return prior ? prior->health : 1.f;
    }
    auto& injury = injuries_.try_emplace(zombie).first->second;
    const double damage = double(amount) * damageMultiplier(region);
    injury.health = static_cast<float>(std::max(0.0, injury.health - damage));
    if (injury.health < 1e-6f) injury.health = 0;
    return injury.health;
}

} // namespace viewer
