#pragma once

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

enum class InjuryType {
    Cut,
    Abrasion,     // Scraped skin.
    Puncture,
    Bruise,
    BluntTrauma,
    Sprain,       // Joint/ligament injury, including a rolled ankle.
    Strain,       // Muscle/tendon injury.
    Dislocation,
    Fracture,
    Crush,
    Burn,
    BloodLoss,
    MinorBruises,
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
    // Damage is a fraction of base health. Regeneration uses original damage
    // and the player's base rate (default: half per game day; twice asleep).
    // IDs stay stable when healed records are removed or snapshots are delayed.
    PlayerInjury(InjuryBodyPart bodyPart, InjuryType type, float damage,
                 float pain = 0, float weakness = 0, InjuryModifiers modifiers = {},
                 std::uint64_t id = 0, float originalDamage = -1)
        : bodyPart_(bodyPart), type_(type), damage_(damage),
          originalDamage_(originalDamage == -1 ? damage : originalDamage),
          pain_(pain), weakness_(weakness), modifiers_(modifiers), id_(id) {
        const bool systemic = type == InjuryType::BloodLoss || type == InjuryType::MinorBruises;
        if (bodyPart < InjuryBodyPart::LeftHand || bodyPart >= InjuryBodyPart::Count ||
            type < InjuryType::Cut || type >= InjuryType::Count ||
            systemic != (bodyPart == InjuryBodyPart::None))
            throw std::invalid_argument("Injury must have a valid location for its type");
        for (const double score : {double(damage), double(pain), double(weakness), originalDamage_})
            if (!std::isfinite(score) || score < 0 || score > 1)
                throw std::invalid_argument("Injury scores must be finite values between 0 and 1");
        if (originalDamage_ < damage || (systemic && modifiers.bleeding))
            throw std::invalid_argument("Invalid original damage or systemic bleeding");
        if (modifiers.dressing > Dressing::Advanced ||
            (modifiers.dressing != Dressing::None && (modifiers.bleeding || systemic)) ||
            (modifiers.splinted && !limb()) || (modifiers.painRelief && systemic))
            throw std::invalid_argument("Invalid injury treatment");
    }

    InjuryBodyPart bodyPart() const { return bodyPart_; }
    InjuryType type() const { return type_; }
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
        return originalDamage_ * regeneration * (modifiers_.dressing == Dressing::Advanced ? 1.5 : 1.);
    }
    InjuryBodyPart bodyPart_;
    InjuryType type_;
    double damage_; // Avoid losing small fixed-step regeneration increments.
    double originalDamage_;
    double pain_, weakness_; // Current scores, healed alongside damage in small steps.
    InjuryModifiers modifiers_;
    std::uint64_t id_;
};

} // namespace viewer
