#include "player_health.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void near(float actual, float expected, const char* message) {
    require(std::abs(actual - expected) < 1e-6f, message);
}
template<class Action> void rejected(Action action) {
    bool invalid = false;
    try { action(); } catch (const std::invalid_argument&) { invalid = true; }
    require(invalid, "Invalid medical data must be rejected");
}
void storageAndValidation() {
    using namespace viewer;
    PlayerHealth player;
    require(player.health() == 1 && player.injuries().empty(), "Players must start at 100% with no injuries");
    player.attributes().setPainTolerance(.35f);
    const auto cut = player.addInjury({InjuryBodyPart::LeftHand, InjuryType::Cut, .1f, .25f, .1f, {true}});
    const auto sprain = player.addInjury({InjuryBodyPart::RightAnkle, InjuryType::Sprain, .2f, .6f, .75f, {false, true}});
    player.addInjury({InjuryBodyPart::None, InjuryType::MinorBruises, .025f});
    near(player.health(), .675f, "Health must subtract every injury's damage, including systemic injuries");
    require(cut != sprain && player.injuries()[0].pain() == .25f && player.injuries()[1].modifiers().swelling,
            "Injuries retain distinct IDs and modifiers");
    auto copy = player;
    require(copy.bandage(cut) && !copy.bleeding() && player.bleeding(), "Players must own independent medical records");
    near(copy.health(), player.health(), "Bandages stop bleeding without healing damage");
    require(!copy.bandage(cut) && !copy.bandage(9999) && !copy.bandage(sprain), "Stale and nonbleeding wounds reject treatment");
    player.addInjury({InjuryBodyPart::Head, InjuryType::Burn, 0});
    require(player.injuries().size() == 3, "Zero damage injuries must disappear immediately");
    for (float invalid : {-1.f, 1.01f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        rejected([&] { player.attributes().setPainTolerance(invalid); });
        rejected([&] { PlayerInjury i(InjuryBodyPart::Head, InjuryType::Burn, invalid); });
        rejected([&] { PlayerInjury i(InjuryBodyPart::Head, InjuryType::Burn, .1f, invalid); });
        rejected([&] { PlayerInjury i(InjuryBodyPart::Head, InjuryType::Burn, .1f, 0, invalid); });
    }
    rejected([] { PlayerInjury i(InjuryBodyPart::None, InjuryType::Cut, .1f); });
    rejected([] { PlayerInjury i(InjuryBodyPart::Head, InjuryType::BloodLoss, .1f); });
    rejected([] { PlayerInjury i(InjuryBodyPart::None, InjuryType::MinorBruises, .1f, 0, 0, {true}); });
    rejected([] { PlayerInjury i(InjuryBodyPart::Count, InjuryType::Cut, .1f); });
    rejected([] { PlayerInjury i(InjuryBodyPart::Head, InjuryType::Count, .1f); });
    rejected([] { PlayerInjury i(InjuryBodyPart::Head, InjuryType::Cut, .1f, 0, 0, {true,false,false,Dressing::Advanced}); });
    rejected([] { PlayerInjury i(InjuryBodyPart::Head, InjuryType::Cut, .1f, 0, 0, {false,false,false,static_cast<Dressing>(99)}); });
    rejected([] { PlayerInjury i(InjuryBodyPart::Head, InjuryType::Cut, .1f, 0, 0, {false,false,false,Dressing::None,true}); });
    rejected([&] { player.addInjury(player.injuries()[0]); });
}
void globalPainRelief() {
    using namespace viewer;
    PlayerHealth health;
    health.attributes().setHealthRegeneration(0);
    health.attributes().setPainTolerance(.5f);
    require(!health.takePainkiller(), "A healthy player cannot waste a dose");
    health.addInjury({InjuryBodyPart::RightHand, InjuryType::Cut, .05, .9, .1});
    health.addInjury({InjuryBodyPart::LeftFoot, InjuryType::Bruise, .02, .2, .15});
    require(health.takePainkiller(), "Could not take the first dose");
    near(health.painRelief(), .2f, "An average player should receive 20 points");
    near(health.feltPain(health.injuries()[0]), .7f, "A dose must affect the hand");
    near(health.feltPain(health.injuries()[1]), 0, "A dose must affect the foot and floor pain at zero");
    near(health.limbPenalty(health.injuries()[1]), .15f, "Relief must leave weakness alone");
    near(health.limbPenalty(health.injuries()[0]), .6f, "Tolerance and relief must combine once");
    near(health.attributes().baseStats().painTolerance, .5f, "The underlying tolerance changed");
    health.addInjury({InjuryBodyPart::Head, InjuryType::Fracture, .1, .6});
    near(health.feltPain(health.injuries().back()), .4f, "New wounds must also receive relief");
    health.advance(100, {12,0}, false);
    near(health.painRelief(), .2f, "Paused time must preserve relief");
    health.advance(100, {12,1200}, true);
    near(health.painRelief(), .1f, "Relief must fade linearly in game time while sleeping");
    near(health.feltPain(health.injuries()[0]), .8f, "Pain must return as the dose wears off");
    require(health.takePainkiller() && health.painkillerDoses().size() == 2, "Allow another dose during relief");
    near(health.painRelief(), .3f, "A second dose should add to the first without refreshing it");
    health.advance(100, {12,1200}, false);
    require(health.painkillerDoses().size() == 1 && health.painReliefHours() == 2, "Only the older dose should expire");
    near(health.painRelief(), .1f, "The later dose must retain its own timer");
    health.advance(100, {12,1200}, false);
    near(health.painRelief(), 0, "Expired doses must clear");
    near(health.feltPain(health.injuries()[0]), .9f, "Relief must never overwrite underlying pain");
    rejected([&] { health.restorePainkiller({-1, .2f}); });
    rejected([&] { health.restorePainkiller({std::numeric_limits<double>::quiet_NaN(), .2f}); });
    rejected([&] { health.restorePainkiller({PlayerHealth::painReliefDurationHours + 1, .2f}); });
    rejected([&] { health.restorePainkiller({1, std::numeric_limits<float>::quiet_NaN()}); });
    rejected([&] { health.restorePainkiller({1, .5f}); });
    rejected([&] { health.restorePainkiller({1, .61f}); });

    health.attributes().setUpperBodyMuscleMass(.5f);
    health.attributes().setLowerBodyMuscleMass(.5f);
    require(health.takePainkiller(), "A later dose should be possible after expiry");
    near(health.painRelief(), .215f, "Minimum muscle mass should give 21.5 points");
    require(health.takePainkiller() && health.takePainkiller() && !health.takePainkiller(),
            "Doses should stack until further relief cannot help");
    near(health.painRelief(), .6f, "Three strong doses cannot exceed the 60 point cap");
    health.attributes().setUpperBodyMuscleMass(2.f);
    near(health.painkillerStrength(), .1925f, "Both muscle attributes should contribute equally");
    health.attributes().setLowerBodyMuscleMass(2.f);
    near(health.painkillerStrength(), .17f, "Maximum muscle mass should give 17 points");
    health.advance(50, {12,1200}, false);
    near(health.painRelief(), .48375f, "Existing doses must keep their strength and fade independently of the cap");
    require(health.takePainkiller(), "There is no cooldown once total relief drops below the cap");
    near(health.painRelief(), .6f, "Mixed doses must still respect the cap");
    rejected([&] { health.restorePainkiller({1, .2f}); }); // Out of expiry order.
}
void injuryProfiles() {
    using namespace viewer;
    using Cause = InjuryCause;
    using Part = InjuryBodyPart;
    const auto impact = [](Cause cause) { return PlayerInjury::impact(Part::LeftAnkle, cause, .1f); };
    struct Case {
        Cause cause;
        InjuryType type;
        float pain, weakness, bleeding, hours, weaknessTreated;
        bool swelling;
    };
    const Case cases[] = {
        {Cause::ZombieStrike, InjuryType::Cut, .3f, .15f, .01f, 48, .075f, false},
        {Cause::DogBite, InjuryType::Puncture, .4f, .25f, .015f, 64, .125f, false},
        {Cause::ZombieGraze, InjuryType::Abrasion, .1f, 0, 0, 16, 0, false},
        {Cause::BirdPass, InjuryType::Abrasion, .1f, 0, 0, 16, 0, false},
        {Cause::Block, InjuryType::Bruise, .3f, 0, 0, 24, 0, false},
        {Cause::HardLanding, InjuryType::Sprain, .4f, .6f, 0, 60, .15f, true},
        {Cause::SevereFall, InjuryType::Fracture, .3f, .5f, 0, 96, .2f, true}
    };
    for (const auto& test : cases) {
        PlayerHealth health;
        const auto id = health.addInjury(impact(test.cause));
        const auto& wound = health.injuries().front();
        require(wound.type() == test.type && wound.cause() == test.cause && wound.modifiers().swelling == test.swelling,
                "Injuries must retain their cause, type and swelling");
        near(wound.pain(), test.pain, "Pain must follow the injury profile");
        near(wound.weakness(), test.weakness, "Weakness must follow the injury profile");
        near(health.bloodLossPerHour(), test.bleeding, "Bleeding must follow the injury profile");
        require(health.bandage(id) == (test.bleeding > 0) && !health.bleeding(), "Only bleeding wounds accept dressings");
        require(health.takePainkiller() && health.treat(id, Treatment::Splint) == (test.weakness > 0) &&
                !health.treat(id, Treatment::Splint), "Only weak limbs accept a single splint");
        near(wound.pain(), test.pain, "A dose must preserve raw wound scores");
        near(health.feltPain(wound), std::max(0.f, test.pain - .2f), "One dose must subtract 20 points for every wound type");
        near(wound.weakness(), test.weaknessTreated, "Splint effectiveness must depend on the injury");
        near(health.recoveryHours(wound, {}, false).value(), test.hours, "Expected awake recovery time");
        health.advance(test.hours * 25, {}, false);
        near(wound.damage(), .05f, "Half the estimated time must heal half of the injury");
        near(health.feltPain(wound), test.pain / 2, "Only healing remains after a dose expires");
        near(health.recoveryHours(wound, {}, true).value(), test.hours / 4, "Expected remaining sleep time");
        health.advance(test.hours * 12.5, {}, true);
        require(health.injuries().empty(), "Sleeping must complete recovery on schedule");
    }

    PlayerHealth mixed;
    const auto cut = mixed.addInjury(impact(Cause::ZombieStrike));
    const auto bite = mixed.addInjury(impact(Cause::DogBite));
    near(mixed.bloodLossPerHour(), .025f, "A bite and a cut must contribute independently to blood loss");
    mixed.advance(50, {}, false);
    near(mixed.injuries().back().originalDamage(), .025f, "One game hour must accumulate both bleeding rates");
    require(mixed.bandage(cut), "Dress the cut");
    near(mixed.bloodLossPerHour(), .015f, "The bite should still bleed");
    require(mixed.treat(bite, Treatment::AdvancedBandage) && !mixed.bleeding(), "Dress the bite");
    near(mixed.recoveryHours(mixed.injuries()[1], {}, false).value(), 31.5f, "Advanced care doubles bite recovery speed");
    const auto graze = mixed.addInjury(impact(Cause::ZombieGraze));
    require(mixed.addBirdAbrasion(Part::LeftHand, .01f, graze) != graze, "Birds must never extend a zombie graze");
    rejected([] { PlayerInjury i(Part::LeftHand, InjuryType::Bruise, .1f, 0, 0, {true}); });
    rejected([] { PlayerInjury i(Part::LeftHand, InjuryType::Cut, .1f, 0, 0, {}, 0, -1, Cause::DogBite); });
    rejected([&] { impact(static_cast<Cause>(15)); });
}
void recoveryEstimates() {
    using namespace viewer;
    PlayerHealth player;
    DayNightCycle cycle;
    const auto id = player.addInjury({InjuryBodyPart::LeftKnee, InjuryType::Cut, .1f, .3f, .15f, {true}});
    const auto estimate = [&](bool sleeping) { return player.recoveryHours(player.injuries().front(), cycle, sleeping); };
    require(estimate(false) == 48 && estimate(true) == 24, "Show in-game hours for a fresh injury");
    cycle.dayLengthSeconds = 0;
    require(!estimate(false), "A frozen clock must suppress recovery estimates");
    cycle.dayLengthSeconds = 2400;
    player.advance(1200, cycle, false);
    require(estimate(false) == 36 && !player.recoveryHours(player.injuries().at(1), cycle, true),
            "Estimate individual wounds while ongoing blood loss has no fixed end time");
    require(player.treat(id, Treatment::AdvancedBandage) && estimate(false) == 24 && estimate(true) == 12 &&
            player.recoveryHours(player.injuries()[1], cycle, false).has_value(),
            "An advanced dressing speeds only the selected wound and stabilizes blood loss");
    player.advance(600, cycle, true);
    near(player.injuries().front().damage(), .0375f, "Six sleeping hours must heal half the remaining dressed wound");
    require(estimate(true) == 6, "Estimates must follow partial healing");
    player.advance(600, cycle, true);
    require(player.injuries().size() == 1 && player.injuries().front().type() == InjuryType::BloodLoss,
            "The wound must clear at the predicted hour without speeding systemic recovery");
    player.attributes().setHealthRegeneration(0);
    require(!estimate(true), "Zero regeneration has no finite sleep estimate");
    player.attributes().setHealthRegeneration(1);
    player.addInjury({InjuryBodyPart::Head, InjuryType::Cut, 1});
    require(!estimate(false), "Dead players have no recovery estimates");
}
void regenerationAndBleeding() {
    using namespace viewer;
    DayNightCycle cycle; cycle.dayLengthSeconds = 1200;
    PlayerHealth awake;
    const auto first = awake.addInjury({InjuryBodyPart::LeftFoot, InjuryType::Cut, .2f});
    awake.addInjury({InjuryBodyPart::None, InjuryType::MinorBruises, .1f});
    auto asleep = awake;
    awake.advance(600, cycle, false);
    near(awake.injuries()[0].damage(), .15f, "Half a day heals a quarter of each original injury");
    near(awake.injuries()[1].damage(), .075f, "Systemic damage shares base regeneration");
    awake.advance(600, cycle, false);
    near(awake.health(), .85f, "One awake day must heal half the original damage");
    asleep.advance(1200, cycle, true);
    require(asleep.health() == 1 && asleep.injuries().empty(), "One day sleeping must fully heal original injuries");
    awake.advance(1200, cycle, false);
    require(awake.health() == 1 && awake.injuries().empty() && !awake.bandage(first), "Healed records and their wound IDs must disappear");
    const auto later = awake.addInjury({InjuryBodyPart::Head, InjuryType::Cut, .1f});
    require(later != first, "Healing must never recycle wound IDs");
    PlayerHealth bleeding;
    const auto wound = bleeding.addInjury({InjuryBodyPart::Head, InjuryType::Cut, .2f, 0, 0, {true}});
    bleeding.advance(50, cycle, false);
    require(bleeding.injuries().size() == 2 && bleeding.injuries()[1].type() == InjuryType::BloodLoss &&
            bleeding.injuries()[1].bodyPart() == InjuryBodyPart::None, "An untreated wound must produce systemic blood loss");
    near(bleeding.injuries()[1].damage(), .009895833f,
         "One game hour adds one percentage point of blood loss, with base regeneration during that hour");
    PlayerHealth fine;
    fine.addInjury({InjuryBodyPart::Head, InjuryType::Cut, .2f, 0, 0, {true}});
    for (int tick = 0; tick < 3000; ++tick) fine.advance(50.0 / 3000, cycle, false);
    near(fine.health(), bleeding.health(), "Blood loss and regeneration must be independent of step size");
    require(bleeding.bandage(wound), "A bleeding wound must accept a bandage");
    const float before = bleeding.injuries()[1].damage();
    bleeding.advance(50, cycle, false);
    require(!bleeding.bleeding() && bleeding.injuries()[1].damage() < before, "Bandaging must stop new blood loss while existing damage heals");
    PlayerHealth frozen;
    frozen.addInjury({InjuryBodyPart::Head, InjuryType::Cut, .2f, 0, 0, {true}});
    cycle.dayLengthSeconds = 0;
    frozen.advance(86400, cycle, true);
    near(frozen.health(), .8f, "A frozen game calendar must freeze healing and blood loss");
    PlayerHealth dead;
    dead.addInjury({InjuryBodyPart::Head, InjuryType::Cut, 1.f, 0, 0, {true}});
    cycle.dayLengthSeconds = 1200;
    dead.advance(2400, cycle, true);
    require(dead.health() == 0 && !dead.bleeding(), "Regeneration must not revive dead players");
}
void bleedOutBetweenUpdates() {
    using namespace viewer;
    PlayerHealth injured;
    for (auto part : {InjuryBodyPart::LeftHand, InjuryBodyPart::RightHand, InjuryBodyPart::Head})
        injured.addInjury(PlayerInjury::impact(part, InjuryCause::ZombieStrike, .32f));
    // At 4% health these three cuts can kill before recovery overtakes
    // bleeding. Checking only at the end of 30 game hours misses that point.
    const DayNightCycle cycle{12, 1200};
    auto hourly = injured;
    for (int hour = 0; hour < 30; ++hour) hourly.advance(50, cycle, false);
    require(hourly.health() == 0, "Untreated cuts should cause a fatal loss of blood");
    auto elapsed = injured;
    elapsed.advance(1500, cycle, false);
    require(elapsed.health() == 0 && !elapsed.bleeding(), "A long update skipped a lethal period of bleeding");
    elapsed.advance(2400, cycle, true);
    require(elapsed.health() == 0, "Sleep revived a player who bled out");

    auto mixed = injured;
    // This older bruise finishes healing early. Its regeneration only
    // offsets bleeding until it disappears.
    mixed.addInjury({InjuryBodyPart::LeftKnee, InjuryType::Bruise, .01f, 0, 0, {}, 0, .5f});
    mixed.advance(1500, cycle, false);
    require(mixed.health() == 0, "Healing from an expired bruise masked a fatal bleed");

    auto dressed = injured;
    require(dressed.bandage(dressed.injuries().front().id()), "Could not dress a bleeding cut");
    auto stepped = dressed;
    for (int hour = 0; hour < 30; ++hour) stepped.advance(50, cycle, false);
    dressed.advance(1500, cycle, false);
    require(dressed.health() > 0 && dressed.bleeding(), "Timely treatment should avert the fatal blood loss");
    near(dressed.health(), stepped.health(), "Treatment outcome changed with update size");
    near(dressed.bloodLoss(), stepped.bloodLoss(), "Blood loss changed with update size");
    injured.advance(1500, cycle, true);
    require(injured.health() > 0 && !injured.bleeding(), "A sleeper's faster recovery should close the cuts");
}
void bloodLossQuery() {
    using namespace viewer;
    PlayerHealth player;
    near(player.bloodLoss(), 0, "Uninjured players must have no blood loss");
    player.addInjury({InjuryBodyPart::Head, InjuryType::Cut, .2f, 0, 0, {true}});
    player.addInjury({InjuryBodyPart::None, InjuryType::MinorBruises, .1f});
    near(player.bloodLoss(), 0, "Bleeding cuts and other damage must not count as blood already lost");
    player.addInjury({InjuryBodyPart::None, InjuryType::BloodLoss, .15f});
    player.addInjury({InjuryBodyPart::None, InjuryType::BloodLoss, .2f});
    near(player.bloodLoss(), .35f, "Blood loss must sum only current systemic blood-loss damage");

    PlayerHealth recovering;
    recovering.addInjury({InjuryBodyPart::None, InjuryType::BloodLoss, .4f, 0, 0, {}, 0, .6f});
    near(recovering.bloodLoss(), .4f, "Healed original blood loss must not remain in the vision score");
    DayNightCycle cycle; cycle.dayLengthSeconds = 1200;
    recovering.advance(600, cycle, false);
    near(recovering.bloodLoss(), .25f, "Blood-loss vision must track current recovery");
    recovering.advance(2400, cycle, false);
    near(recovering.bloodLoss(), 0, "Fully recovered blood loss must clear the vision score");

    PlayerHealth excessive;
    excessive.addInjury({InjuryBodyPart::None, InjuryType::BloodLoss, .7f});
    excessive.addInjury({InjuryBodyPart::None, InjuryType::BloodLoss, .6f});
    near(excessive.bloodLoss(), 1, "Blood-loss presentation must clamp aggregate damage at one");
}
void attributeRegeneration() {
    using namespace viewer;
    PlayerHealth player;
    player.attributes().setHealth(2);
    player.attributes().setHealthRegeneration(1);
    player.attributes().setPainTolerance(.4f);
    player.addInjury({InjuryBodyPart::LeftFoot, InjuryType::Bruise, .2f});
    near(player.health(), 1.6f, "Current health must apply fractional injury damage to base health");
    player.advance(300, {12, 1200}, false);
    near(player.health(), 1.8f, "The bruise multiplier must scale the player's chosen regeneration");
    near(player.attributes().baseStats().health, 2, "Injuries and healing must not change base health");
    near(player.attributes().baseStats().healthRegeneration, 1, "Healing must not alter its base regeneration rate");
    player.attributes().setHealthRegeneration(0);
    player.advance(1200, {12, 1200}, true);
    near(player.health(), 1.8f, "Zero base regeneration must disable healing even asleep");
    PlayerHealth bleeding;
    bleeding.attributes().setHealthRegeneration(0);
    bleeding.addInjury({InjuryBodyPart::Head, InjuryType::Cut, .1f, 0, 0, {true}});
    bleeding.advance(50, {12, 1200}, false);
    near(bleeding.health(), .89f, "Zero regeneration must preserve blood loss and terminate integration");
}
}
int main() {
    try {
        storageAndValidation();
        globalPainRelief();
        injuryProfiles();
        regenerationAndBleeding();
        bleedOutBetweenUpdates();
        recoveryEstimates();
        bloodLossQuery();
        attributeRegeneration();
        std::cout << "Player health and regeneration tests passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
