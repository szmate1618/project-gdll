#pragma once

#include <cstdint>
#include <stdexcept>

namespace viewer {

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
    Hypoxia,
    Count
};

// Keep the source on the record. A zombie graze and a bird pass are both
// abrasions, but only the latter can extend a pass or trigger bird feedback.
enum class InjuryCause : std::uint8_t {
    Unspecified, ZombieStrike, ZombieGraze, DogBite, BirdPass, Block, HardLanding, SevereFall, BodyImpact
};

constexpr InjuryType injuryTypeFor(InjuryCause cause) {
    switch (cause) {
    case InjuryCause::Unspecified:
    case InjuryCause::ZombieStrike: return InjuryType::Cut;
    case InjuryCause::ZombieGraze:
    case InjuryCause::BirdPass: return InjuryType::Abrasion;
    case InjuryCause::DogBite: return InjuryType::Puncture;
    case InjuryCause::Block: return InjuryType::Bruise;
    case InjuryCause::HardLanding: return InjuryType::Sprain;
    case InjuryCause::SevereFall: return InjuryType::Fracture;
    case InjuryCause::BodyImpact: return InjuryType::BluntTrauma;
    }
    throw std::invalid_argument("Unknown injury cause");
}

struct InjuryProfile {
    float pain, weakness; // Multipliers of the initial fraction of base health lost.
    double healing;       // Multiplier of the player's daily regeneration rate.
    double bleeding;      // Fraction of base health lost per game hour while bleeding.
    bool swelling = false;
    float splintRelief = .5f; // Fraction of the current weakness removed.
    float advancedHealing = 1.5f;
};

// Game balance only. An explicit medical record (including network restore)
// keeps its current scores and modifiers, even after treatment or healing.
constexpr InjuryProfile injuryProfile(InjuryType type) {
    switch (type) {
    case InjuryType::Cut:         return {3, 1.5f, 1, .01};
    case InjuryType::Abrasion:    return {1, 0, 3, 0};
    case InjuryType::Puncture:    return {4, 2.5f, .75, .015, false, .5f, 2};
    case InjuryType::Bruise:      return {3, 0, 2, 0};
    case InjuryType::BluntTrauma: return {3, 2, .8, 0, true};
    // Movement follows the worse of pain and weakness. Let a splint
    // ease the initial limp from a fall before pain relief is applied.
    case InjuryType::Sprain:      return {4, 6, .8, 0, true, .75f};
    case InjuryType::Strain:      return {4, 3, 1.5, 0};
    case InjuryType::Dislocation: return {5, 6, .6, 0, true};
    case InjuryType::Fracture:    return {3, 5, .5, 0, true, .6f};
    case InjuryType::Crush:       return {4, 5, .5, .01, true};
    case InjuryType::Burn:        return {5, 1, .75, 0};
    case InjuryType::Hypoxia:
    case InjuryType::BloodLoss:
    case InjuryType::MinorBruises: return {0, 0, 1, 0};
    case InjuryType::Count: break;
    }
    throw std::invalid_argument("Unknown injury type");
}
} // namespace viewer
