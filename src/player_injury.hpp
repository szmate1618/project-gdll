#pragma once

#include "player_injury_profile.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>

namespace viewer {

// Health locations are separate from the coarser rendered/physical PlayerBodyPart.
enum class InjuryBodyPart {
    LeftHand, RightHand,
    LeftForearm, RightForearm,
    LeftUpperArm, RightUpperArm,
    LeftWrist, RightWrist,
    LeftElbow, RightElbow,
    LeftShoulder, RightShoulder,
    LeftFoot, RightFoot,
    LeftLowerLeg, RightLowerLeg,
    LeftUpperLeg, RightUpperLeg,
    LeftAnkle, RightAnkle,
    LeftKnee, RightKnee,
    LeftHip, RightHip,
    Pelvis, LowerTorso, UpperTorso, Head, Neck,
    None, // Systemic injuries have no anatomical location.
    Count
};

enum class Treatment { Bandage, AdvancedBandage, Painkiller, Splint };
enum class Dressing : std::uint8_t { None, Standard, Advanced };

// Scores already reflect any treatments. These markers prevent repeat
// applications and persist until the individual wound heals.
struct InjuryModifiers {
    bool bleeding = false;
    bool swelling = false;
    bool infected = false;
    Dressing dressing = Dressing::None;
    bool painRelief = false;
    bool splinted = false;
};

class PlayerInjury {
public:
    static PlayerInjury impact(InjuryBodyPart part, InjuryCause cause, float fraction) {
        const auto type = injuryTypeFor(cause);
        const auto profile = injuryProfile(type);
        return {part, type, fraction, std::min(1.f, profile.pain * fraction),
                std::min(1.f, profile.weakness * fraction), {profile.bleeding > 0, profile.swelling},
                0, -1, cause};
    }

    // Damage is a fraction of base health. This constructor restores current
    // scores without reapplying impact or treatment effects.
    // IDs stay stable when healed records are removed or snapshots are delayed.
    PlayerInjury(InjuryBodyPart bodyPart, InjuryType type, float damage,
                 float pain = 0, float weakness = 0, InjuryModifiers modifiers = {},
                 std::uint64_t id = 0, float originalDamage = -1,
                 InjuryCause cause = InjuryCause::Unspecified)
        : bodyPart_(bodyPart), type_(type), cause_(cause), damage_(damage),
          originalDamage_(originalDamage == -1 ? damage : originalDamage),
          pain_(pain), weakness_(weakness), modifiers_(modifiers), id_(id) {
        const bool systemic = type == InjuryType::BloodLoss || type == InjuryType::MinorBruises ||
                              type == InjuryType::Hypoxia;
        if (bodyPart < InjuryBodyPart::LeftHand || bodyPart >= InjuryBodyPart::Count ||
            type < InjuryType::Cut || type >= InjuryType::Count ||
            systemic != (bodyPart == InjuryBodyPart::None))
            throw std::invalid_argument("Injury must have a valid location for its type");
        if (cause != InjuryCause::Unspecified && injuryTypeFor(cause) != type)
            throw std::invalid_argument("Injury type does not match its cause");
        for (const double score : {double(damage), double(pain), double(weakness), originalDamage_})
            if (!std::isfinite(score) || score < 0 || score > 1)
                throw std::invalid_argument("Injury scores must be finite values between 0 and 1");
        if (originalDamage_ < damage || (modifiers.bleeding && profile().bleeding == 0))
            throw std::invalid_argument("Invalid original damage or bleeding for injury type");
        if (modifiers.dressing > Dressing::Advanced ||
            (modifiers.dressing != Dressing::None && (modifiers.bleeding || profile().bleeding == 0)) ||
            (modifiers.splinted && !limb()) || (modifiers.painRelief && systemic))
            throw std::invalid_argument("Invalid injury treatment");
    }

    InjuryBodyPart bodyPart() const { return bodyPart_; }
    InjuryType type() const { return type_; }
    InjuryCause cause() const { return cause_; }
    InjuryProfile profile() const { return injuryProfile(type_); }
    double bloodLossPerHour() const {
        return modifiers_.bleeding ? profile().bleeding : 0.;
    }
    double healingMultiplier() const {
        const auto rates = profile();
        return rates.healing * (modifiers_.dressing == Dressing::Advanced ? rates.advancedHealing : 1.);
    }
    float damage() const { return static_cast<float>(damage_); }
    float originalDamage() const { return static_cast<float>(originalDamage_); }
    float pain() const { return static_cast<float>(pain_); }
    float weakness() const { return static_cast<float>(weakness_); }
    // Both limbs use current scores. Tolerance offsets pain only, so even
    // complete pain relief leaves the wound's weakness in effect.
    float limbPenalty(float painTolerance) const {
        return std::max(weakness(), pain() - painTolerance / 5);
    }
    std::uint64_t id() const { return id_; }
    const InjuryModifiers& modifiers() const { return modifiers_; }
    bool canTreat(Treatment treatment) const {
        if (bodyPart_ == InjuryBodyPart::None || damage_ <= 0) return false;
        switch (treatment) {
        case Treatment::Bandage:
        case Treatment::AdvancedBandage: return modifiers_.bleeding;
        case Treatment::Painkiller: return pain_ > 0 && !modifiers_.painRelief;
        case Treatment::Splint: return limb() && weakness_ > 0 && !modifiers_.splinted;
        }
        return false;
    }

private:
    friend class PlayerHealth;
    bool limb() const {
        return bodyPart_ >= InjuryBodyPart::LeftHand && bodyPart_ <= InjuryBodyPart::RightHip;
    }
    double healingPerDay(double regeneration) const {
        return originalDamage_ * regeneration * healingMultiplier();
    }
    InjuryBodyPart bodyPart_;
    InjuryType type_;
    InjuryCause cause_;
    double damage_; // Avoid losing small fixed-step regeneration increments.
    double originalDamage_;
    double pain_, weakness_; // Current scores, healed alongside damage in small steps.
    InjuryModifiers modifiers_;
    std::uint64_t id_;
};

} // namespace viewer
