#include "player_landing.hpp"
#include "fps_controller.hpp"
#include "player_vitals.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace viewer {
namespace {
using Site = InjuryBodyPart;
using Cause = InjuryCause;
constexpr float sprainSpeed = 7.f, fractureSpeed = 10.f;
constexpr float sprainDamage = .06f, fractureDamage = .18f;

float damageFraction(float speed, float sensitivity) {
    const float fracture = fractureDamage + .02f * (speed - fractureSpeed);
    if (speed < fractureSpeed) {
        // Keep the 7–9 m/s sprain curve. Blend over the last m/s so the
        // change to a fracture preserves the damage and its slope.
        const float sprain = sprainDamage + .015f * (speed - sprainSpeed);
        return glm::mix(sprain, fracture, glm::smoothstep(fractureSpeed - 1.f, fractureSpeed, speed));
    }
    // At the physics handoff the extra term and its slope are both zero.
    const float excess = std::max(0.f, speed - physicalFallSpeed);
    return std::min(1.f, fracture + sensitivity * excess * excess);
}

float sensitivity(Site site, bool rolled) {
    // A roll can spread the load, but direct head contact is still dangerous.
    if (site == Site::Head) return .006f;
    if (rolled) return .0005f;
    switch (site) {
    case Site::Pelvis: case Site::LowerTorso: case Site::UpperTorso: return .003f;
    default: return .002f;
    }
}

PlayerInjury landingInjury(Site site, float speed, double share, double damage) {
    // Each of two equally loaded limbs can fracture at the usual threshold.
    // A lightly loaded wrist or ankle can still sprain on a severe fall.
    const bool fracture = speed >= fractureSpeed && share >= fractureDamage / 2;
    const bool sprain = share >= sprainDamage / 2;
    switch (site) {
    case Site::LeftLowerLeg: case Site::RightLowerLeg:
        if (fracture) return PlayerInjury::impact(site, Cause::SevereFall, damage);
        if (sprain) {
            const auto ankle = site == Site::LeftLowerLeg ? Site::LeftAnkle : Site::RightAnkle;
            return PlayerInjury::impact(ankle, Cause::HardLanding, damage);
        }
        break;
    case Site::LeftWrist: case Site::RightWrist:
        if (!fracture && sprain) return PlayerInjury::impact(site, Cause::HardLanding, damage);
        [[fallthrough]];
    case Site::LeftForearm: case Site::RightForearm:
    case Site::LeftUpperArm: case Site::RightUpperArm:
    case Site::LeftUpperLeg: case Site::RightUpperLeg:
        if (fracture) return PlayerInjury::impact(site, Cause::SevereFall, damage);
        break;
    default: break;
    }
    return PlayerInjury::impact(site, Cause::BodyImpact, damage);
}
} // namespace

bool PlayerVitals::applyLanding(const LandingImpact& impact) {
    if (!std::isfinite(impact.speed) || impact.speed < sprainSpeed || health() <= 0) return false;
    const auto& impulses = impact.impulses;
    const double total = std::accumulate(impulses.begin(), impulses.end(), 0.);
    if (!(total > 0)) return false;

    // Ignore glancing contacts below 5% of the load. Redistribute their share
    // across the actual supporting sites so extra contacts never add damage.
    const double minimum = total * .05;
    double load = 0, weighted = 0;
    std::size_t last = 0;
    for (std::size_t i = 0; i < impulses.size(); ++i) {
        if (impulses[i] < minimum) continue;
        last = i;
        load += impulses[i];
        weighted += impulses[i] * sensitivity(Site(i), impact.rolled);
    }
    if (load == 0) return false;
    const float fraction = damageFraction(impact.speed, float(weighted / load));
    const float lethal = health_.lethalDamageFraction();
    const double loss = std::min(fraction, lethal);
    for (std::size_t i = 0; i <= last; ++i) {
        if (impulses[i] < minimum) continue;
        const double weight = impulses[i] / load;
        // Consume any rounding remainder on a lethal hit, including after healing.
        const double damage = i == last && fraction >= lethal ? health_.lethalDamageFraction() : loss * weight;
        health_.addInjury(landingInjury(Site(i), impact.speed, fraction * weight, damage));
    }
    ++damageEvents_;
    return true;
}

bool receivePlayerLanding(PlayerVitals& vitals, PlayerLanding landing) {
    if (landing.speed < sprainSpeed) return false;
    LandingImpact impact{landing.speed};
    impact.add(landing.left ? Site::LeftLowerLeg : Site::RightLowerLeg, 1);
    return vitals.applyLanding(impact);
}
} // namespace viewer
