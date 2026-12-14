#pragma once

#include "player_injury.hpp"
#include "day_night_clock.hpp"
#include "player_attributes.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace viewer {

// Current health comes from base health and injuries, whose damage remains a
// fraction of the full pool. Medical presentation copies retain stable IDs.
class PlayerHealth {
public:
    static constexpr double bloodLossPerGameHour = .01;

    PlayerAttributes& attributes() { return attributes_; }
    const PlayerAttributes& attributes() const { return attributes_; }

    float health() const {
        double damage = 0;
        for (const auto& injury : injuries_) damage += injury.damage_;
        const double maximum = attributes_.baseStats().health;
        return static_cast<float>(maximum * std::clamp(1.0 - damage, 0.0, 1.0));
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
    bool bleeding() const {
        return health() > 0 && std::any_of(injuries_.begin(), injuries_.end(),
            [](const auto& injury) { return injury.modifiers_.bleeding; });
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
    bool bandage(std::uint64_t id) {
        for (auto& injury : injuries_) if (injury.id_ == id && injury.modifiers_.bleeding && health() > 0) {
            injury.modifiers_.bleeding = false;
            return true;
        }
        return false;
    }
    // Simulation time already includes shared sleep acceleration. Apply the
    // additional 2x healing bonus only to sleepers, never to their guards.
    void advance(double seconds, const DayNightCycle& cycle, bool sleeping) {
        if (!std::isfinite(seconds) || seconds <= 0 || !std::isfinite(cycle.dayLengthSeconds) || cycle.dayLengthSeconds <= 0 || health() <= 0) return;
        double days = seconds / cycle.dayLengthSeconds;
        const double regeneration = attributes_.baseStats().healthRegeneration * (sleeping ? 2 : 1);
        while (days > 1e-12 && health() > 0) {
            double step = days, bleedingRate = 0;
            PlayerInjury* blood = nullptr;
            for (auto& injury : injuries_) {
                if (injury.type_ == InjuryType::BloodLoss) blood = &injury;
                else if (injury.modifiers_.bleeding) {
                    bleedingRate += 24 * bloodLossPerGameHour;
                    // Integrate only while this wound still exists.
                    if (regeneration > 0)
                        step = std::min(step, injury.damage_ / (injury.originalDamage_ * regeneration));
                }
            }
            const double originalBlood = blood ? blood->originalDamage_ : 0;
            // Newly lost blood shares the same regeneration rule. Integrate its
            // growing original damage so results do not depend on tick size.
            const double growth = originalBlood < 1 ? bleedingRate : 0;
            if (growth > 0) step = std::min(step, (1 - originalBlood) / growth);
            for (auto& injury : injuries_) if (&injury != blood) {
                const double previous = injury.damage_;
                injury.damage_ = std::max(0.0, previous - step * injury.originalDamage_ * regeneration);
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
                const auto id = addInjury({InjuryBodyPart::None, InjuryType::BloodLoss,
                    static_cast<float>(std::min(1.0, bloodDamage)), 0, 0, {}, 0, static_cast<float>(bloodOriginal)});
                (void)id;
                injuries_.back().damage_ = std::min(1.0, bloodDamage);
                injuries_.back().originalDamage_ = bloodOriginal;
            }
            injuries_.erase(std::remove_if(injuries_.begin(), injuries_.end(),
                [](const auto& injury) { return injury.damage_ <= 1e-10; }), injuries_.end());
            days -= step;
        }
    }

private:
    PlayerAttributes attributes_;
    std::uint64_t nextId_ = 1;
    std::vector<PlayerInjury> injuries_;
};

} // namespace viewer
