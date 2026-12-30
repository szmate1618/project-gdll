#pragma once

#include "player_injury.hpp"
#include "day_night_clock.hpp"
#include "player_attributes.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>

namespace viewer {

struct PainkillerDose {
    double hoursRemaining;
    float strength; // Initial reduction as a fraction of the pain scale, fixed when taken.
};

// Current health comes from base health and injuries, whose damage remains a
// fraction of the full pool. Medical presentation copies retain stable IDs.
class PlayerHealth {
public:
    PlayerAttributes& attributes() { return attributes_; }
    const PlayerAttributes& attributes() const { return attributes_; }

    float health() const {
        return static_cast<float>(attributes_.baseStats().health * remainingFraction());
    }
    // Wounds heal in double precision, but combat hit amounts are floats.
    // Round up only the final hit so it consumes the entire remaining pool.
    float lethalDamageFraction() const {
        const double remaining = remainingFraction();
        const float fraction = static_cast<float>(remaining);
        return fraction < remaining ? std::nextafter(fraction, 1.f) : fraction;
    }
    // Current systemic blood loss, normalized so 1 = 100%. Other injuries and
    // the original amount already healed do not contribute to vision effects.
    float bloodLoss() const {
        double damage = 0;
        for (const auto& injury : injuries_)
            if (injury.type_ == InjuryType::BloodLoss) damage += injury.damage_;
        return static_cast<float>(std::clamp(damage, 0.0, 1.0));
    }
    const std::vector<PlayerInjury>& injuries() const { return injuries_; }
    static constexpr double painReliefDurationHours = 4;
    static constexpr float maximumPainRelief = .6f;
    const std::vector<PainkillerDose>& painkillerDoses() const { return doses_; }
    float painkillerStrength() const {
        const auto base = attributes_.baseStats();
        return strengthForMuscleMass((base.upperBodyMuscleMass + base.lowerBodyMuscleMass) / 2);
    }
    double painReliefHours() const { return doses_.empty() ? 0 : doses_.back().hoursRemaining; }
    float painRelief() const {
        double total = 0;
        for (const auto& dose : doses_) total += dose.strength * dose.hoursRemaining / painReliefDurationHours;
        return std::min(maximumPainRelief, static_cast<float>(total));
    }
    // A snapshot can outlive the wounds that prompted a dose. Keep doses in
    // order of expiry, including the original 50-point dose from older saves.
    void restorePainkiller(PainkillerDose dose) {
        if (!(dose.hoursRemaining > 0 && dose.hoursRemaining <= painReliefDurationHours) ||
            dose.hoursRemaining < painReliefHours() ||
            (dose.strength != .5f && !(dose.strength >= strengthForMuscleMass(PlayerAttributes::maximumMuscleMass) &&
                                       dose.strength <= strengthForMuscleMass(PlayerAttributes::minimumMuscleMass))))
            throw std::invalid_argument("Invalid painkiller dose");
        doses_.push_back(dose);
    }
    float feltPain(const PlayerInjury& wound) const { return std::max(0.f, wound.pain() - painRelief()); }
    float effectivePain(const PlayerInjury& wound) const {
        return std::max(0.f, feltPain(wound) - attributes_.baseStats().painTolerance / 5);
    }
    float limbPenalty(const PlayerInjury& wound) const { return std::max(wound.weakness(), effectivePain(wound)); }
    bool canTakePainkiller() const {
        const float relief = painRelief();
        return relief < maximumPainRelief && health() > 0 && std::any_of(injuries_.begin(), injuries_.end(),
            [relief](const auto& wound) { return wound.bodyPart() != InjuryBodyPart::None && wound.pain() > relief; });
    }
    bool takePainkiller() {
        if (!canTakePainkiller()) return false;
        doses_.push_back({painReliefDurationHours, painkillerStrength()});
        return true;
    }
    bool bleeding() const {
        return health() > 0 && std::any_of(injuries_.begin(), injuries_.end(),
            [](const auto& injury) { return injury.modifiers_.bleeding; });
    }
    double bloodLossPerHour() const {
        double rate = 0;
        for (const auto& injury : injuries_) rate += injury.bloodLossPerHour();
        return rate;
    }
    std::uint64_t addInjury(PlayerInjury injury) {
        if (injury.damage_ == 0) return 0;
        if (injury.id_ == 0) injury.id_ = nextId_;
        if (injury.id_ == std::numeric_limits<std::uint64_t>::max() ||
            std::any_of(injuries_.begin(), injuries_.end(), [&](const auto& i) { return i.id_ == injury.id_; }))
            throw std::invalid_argument("Invalid or duplicate injury ID");
        nextId_ = std::max(nextId_, injury.id_ + 1);
        injuries_.push_back(injury);
        return injury.id_;
    }
    void addHypoxia(float fraction) {
        if (!(fraction > 0 && fraction <= 1)) throw std::invalid_argument("Invalid hypoxia damage");
        for (auto& injury : injuries_) if (injury.type_ == InjuryType::Hypoxia) {
            injury.damage_ = std::min(1., injury.damage_ + fraction);
            injury.originalDamage_ = std::min(1., injury.originalDamage_ + fraction);
            return;
        }
        addInjury({InjuryBodyPart::None, InjuryType::Hypoxia, fraction});
    }
    // Consecutive contacts in one fly-through share the first abrasion.
    // Keep the underlying pain independent of temporary relief applied mid-pass.
    std::uint64_t addBirdAbrasion(InjuryBodyPart part, double fraction, std::uint64_t previous) {
        if (!(fraction > 0 && fraction <= 1)) throw std::invalid_argument("Invalid abrasion damage");
        for (auto& injury : injuries_) if (injury.id_ == previous && injury.cause_ == InjuryCause::BirdPass) {
            injury.damage_ = std::min(1., injury.damage_ + fraction);
            injury.originalDamage_ = std::min(1., injury.originalDamage_ + fraction);
            injury.pain_ = std::min(1., injury.pain_ + fraction * injury.profile().pain);
            return previous;
        }
        return addInjury(PlayerInjury::impact(part, InjuryCause::BirdPass, fraction));
    }
    bool treat(std::uint64_t id, Treatment treatment) {
        if (treatment == Treatment::Painkiller) return id == 0 && takePainkiller();
        if (health() <= 0) return false;
        for (auto& injury : injuries_) if (injury.id_ == id && injury.canTreat(treatment)) {
            auto& status = injury.modifiers_;
            switch (treatment) {
            case Treatment::Bandage:
            case Treatment::AdvancedBandage:
                status.bleeding = false;
                status.dressing = treatment == Treatment::Bandage ? Dressing::Standard : Dressing::Advanced;
                break;
            case Treatment::Painkiller: return false;
            case Treatment::Splint:
                injury.weakness_ *= 1. - injury.profile().splintRelief;
                status.splinted = true;
                break;
            }
            return true;
        }
        return false;
    }
    bool bandage(std::uint64_t id) { return treat(id, Treatment::Bandage); }

    // In-game hours for this record at a constant rate. While wounds are
    // bleeding the systemic blood pool is still changing independently.
    std::optional<double> recoveryHours(const PlayerInjury& injury, const DayNightCycle& cycle, bool sleeping) const {
        if (!std::isfinite(cycle.dayLengthSeconds) || cycle.dayLengthSeconds <= 0 || health() <= 0 ||
            (injury.type_ == InjuryType::BloodLoss && bleeding())) return std::nullopt;
        const auto rate = injury.healingPerDay(regenerationRate(sleeping));
        if (rate <= 0) return std::nullopt;
        return 24 * injury.damage_ / rate;
    }
    // Simulation time already includes shared sleep acceleration. Apply the
    // additional 2x healing bonus only to sleepers, never to their guards.
    void advance(double seconds, const DayNightCycle& cycle, bool sleeping) {
        if (!std::isfinite(seconds) || seconds <= 0 || !std::isfinite(cycle.dayLengthSeconds) || cycle.dayLengthSeconds <= 0 || health() <= 0) return;
        double days = seconds / cycle.dayLengthSeconds;
        // Sleep increases healing, but only elapsed game time wears off a dose.
        for (auto& dose : doses_) dose.hoursRemaining -= days * 24;
        doses_.erase(std::remove_if(doses_.begin(), doses_.end(),
            [](const auto& dose) { return dose.hoursRemaining < 1e-10; }), doses_.end());
        const double regeneration = regenerationRate(sleeping);
        while (days > 1e-12 && health() > 0) {
            double step = days, bleedingRate = 0, healingRate = 0;
            PlayerInjury* blood = nullptr;
            for (auto& injury : injuries_) {
                if (injury.type_ == InjuryType::BloodLoss) blood = &injury;
                else {
                    bleedingRate += 24 * injury.bloodLossPerHour();
                    const double rate = injury.healingPerDay(regeneration);
                    healingRate += rate;
                    // A closing wound changes the combined rate, even if dressed.
                    if (rate > 0) step = std::min(step, injury.damage_ / rate);
                }
            }
            const double originalBlood = blood ? blood->originalDamage_ : 0;
            // Newly lost blood shares the same regeneration rule. Integrate its
            // growing original damage so results do not depend on tick size.
            const double growth = originalBlood < 1 ? bleedingRate : 0;
            if (growth > 0) {
                step = std::min(step, (1 - originalBlood) / growth);
                // Recovery of lost blood grows as the player bleeds. Check the
                // lowest health in this interval before allowing recovery.
                if (regeneration > 0) {
                    const double lossRate = bleedingRate - healingRate - regeneration * originalBlood;
                    const double minimumHealthTime = lossRate / (regeneration * growth);
                    if (minimumHealthTime > 1e-12) step = std::min(step, minimumHealthTime);
                }
            }
            for (auto& injury : injuries_) if (&injury != blood) {
                const double previous = injury.damage_;
                injury.damage_ = std::max(0.0, previous - step * injury.healingPerDay(regeneration));
                // Scale the current scores so partially healed medical records
                // resume at the same severity after a snapshot round trip.
                const double remaining = injury.damage_ / previous;
                injury.pain_ *= remaining;
                injury.weakness_ *= remaining;
            }
            const double bloodDamage = std::max(0.0, (blood ? blood->damage_ : 0) + bleedingRate * step -
                regeneration * (originalBlood * step + growth * step * step / 2));
            const double bloodOriginal = std::min(1.0, originalBlood + growth * step);
            if (blood) {
                blood->damage_ = std::min(1.0, bloodDamage);
                blood->originalDamage_ = bloodOriginal;
            } else if (bloodDamage > 1e-10) {
                addInjury({InjuryBodyPart::None, InjuryType::BloodLoss,
                    std::min(1.0, bloodDamage), 0, 0, {}, 0, bloodOriginal});
            }
            injuries_.erase(std::remove_if(injuries_.begin(), injuries_.end(),
                [](const auto& injury) { return injury.damage_ <= 1e-10; }), injuries_.end());
            days -= step;
        }
    }

private:
    static constexpr float strengthForMuscleMass(float mass) {
        return .2f - .03f * (mass - 1.f);
    }
    double remainingFraction() const {
        double damage = 0;
        for (const auto& injury : injuries_) damage += injury.damage_;
        return std::clamp(1.0 - damage, 0.0, 1.0);
    }
    double regenerationRate(bool sleeping) const {
        return attributes_.baseStats().healthRegeneration * (sleeping ? 2. : 1.);
    }
    PlayerAttributes attributes_;
    std::vector<PainkillerDose> doses_;
    std::uint64_t nextId_ = 1;
    std::vector<PlayerInjury> injuries_;
};

} // namespace viewer
