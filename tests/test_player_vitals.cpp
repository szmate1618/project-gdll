#include "player_vitals.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void finalHitAfterInjury() {
    using Part = viewer::InjuryBodyPart;
    for (float base : {1.f, 1.3f, 2.f}) {
        viewer::PlayerVitals injured;
        injured.attributes().setHealth(base);
        injured.applyDamage(.25f, Part::UpperTorso);
        injured.advance(1.f / 60, {}, false);
        const auto remaining = injured.health();
        auto survivor = injured;
        survivor.applyDamage(std::nextafter(remaining, 0.f), Part::Head);
        require(survivor.health() > 0, "A hit below remaining health killed the player");
        viewer::PlayerVitals critical;
        critical.attributes().setHealth(base);
        critical.applyDamage(.995f * base, Part::UpperTorso);
        critical.advance(1.f / 60, {}, false);
        require(critical.health() > 0 && critical.health() < .01f * base, "Expected less than one percent health");
        critical.birdContact(1, Part::LeftWrist);
        require(critical.health() == 0, "Capped bird damage left a critically injured player alive");
        auto submerged = injured;
        require(submerged.drown(1.f) && submerged.health() == 0,
                "Full hypoxia damage left an injured player alive");
        for (const float hit : {remaining, base * 2}) {
            auto player = injured;
            require(player.applyDamage(hit, Part::Head) == remaining && player.health() == 0,
                    "A lethal hit left a fraction of health after bleeding and recovery");
            player.advance(60, {}, false);
            require(!player.bleeding() && player.health() == 0 && player.damageEvents() == 2,
                    "A depleted player continued recovering or bleeding");
        }
    }
}
void scaledHitThreshold(float base, double elapsed) {
    using namespace viewer;
    PlayerVitals injured;
    injured.attributes().setHealth(base);
    injured.applyDamage(.33f, InjuryBodyPart::LeftForearm, InjuryCause::DogBite);
    injured.advance(elapsed, {}, false);
    const float remaining = injured.health();
    // At base health 0.8 and 1.3, adjacent hit amounts can round to
    // the same float when expressed as fractions of the player's pool.
    auto survivor = injured;
    survivor.applyDamage(std::nextafter(remaining, 0.f), InjuryBodyPart::Head, InjuryCause::ZombieStrike);
    injured.applyDamage(remaining, InjuryBodyPart::Head, InjuryCause::ZombieStrike);
    if (!(survivor.health() > 0 && survivor.health() < 1e-6f && survivor.bleeding() &&
          injured.health() == 0 && !injured.bleeding()))
        throw std::runtime_error("Wrong lethal threshold at base health " + std::to_string(base) +
                                 " after " + std::to_string(elapsed) + " seconds");
}
void repeatedDrowning() {
    using namespace viewer;
    PlayerVitals submerged;
    submerged.attributes().setHealth(1.5f);
    for (int tick = 0; tick < 9; ++tick) require(submerged.drown(.1f), "Missed a hypoxia event");
    require(std::abs(submerged.health() - .15f) < 1e-6f && submerged.healthState().injuries().size() == 1,
            "Repeated hypoxia should use the base pool and share one injury");
    require(submerged.drown(.1f) && submerged.health() == 0 && !submerged.drown(.1f) &&
            submerged.damageEvents() == 10, "Hypoxia did not stop at death");
}
void repeatedBirdContacts() {
    using namespace viewer;
    for (int contactsPerPass = 1; contactsPerPass <= 5; ++contactsPerPass) {
        PlayerVitals player;
        player.attributes().setHealthRegeneration(0);
        for (int hit = 0; hit < 99; ++hit) {
            if (hit && hit % contactsPerPass == 0) player.advance(30, {}, false);
            player.birdContact(1 + hit / contactsPerPass, InjuryBodyPart::LeftWrist);
        }
        require(std::abs(player.health() - .01f) < 1e-6f, "Ninety-nine contacts should leave one percent health");
        player.birdContact(1 + 99 / contactsPerPass, InjuryBodyPart::Head);
        require(player.health() == 0, "One hundred one-percent hits without healing should be lethal");
        require(player.healthState().injuries().size() == 1 + 99u / contactsPerPass,
                "Each bird pass should leave exactly one abrasion");
        player.birdContact(101, InjuryBodyPart::Head);
        require(player.damageEvents() == 100, "A dead player received another bird hit");
    }
}
}
int main() {
    try {
        finalHitAfterInjury();
        for (int percent = 50; percent <= 250; ++percent)
            for (double elapsed : {0., 1. / 60, 30.})
                scaledHitThreshold(percent / 100.f, elapsed);
        repeatedDrowning();
        repeatedBirdContacts();
        using Part = viewer::InjuryBodyPart;
        viewer::PlayerVitals player;
        require(player.health() == 1.f && player.weariness() == 0 && !player.bleeding(), "Players begin at full normalized health");
        require(player.applyDamage(1e-9f, Part::Head) == 0 && player.healthState().injuries().empty(), "Unrepresentable damage must not create wounds");
        require(std::abs(player.applyDamage(.125f, Part::LeftWrist) - .125f) < 1e-6f && player.health() == .875f, "Damage retains fractions of health");
        const auto& injury = player.healthState().injuries().at(0);
        require(injury.type() == viewer::InjuryType::Cut && injury.damage() == .125f && injury.modifiers().bleeding &&
                injury.bodyPart() == Part::LeftWrist && injury.pain() == .375f && injury.weakness() == .1875f,
                "Direct combat damage must create a located bleeding wound carrying its severity");
        require(player.healthState().bandage(injury.id()) && !player.bleeding(), "Treating the only wound stops bleeding");
        require(injury.pain() == .375f && injury.weakness() == .1875f, "Bandaging cannot erase pain or weakness");
        auto recovering = player;
        for (int tick = 0; tick < 72000; ++tick) recovering.advance(1. / 60, {12, 1200}, false);
        const auto& healed = recovering.healthState().injuries().front();
        require(healed.damage() == .0625f && healed.pain() == .1875f && healed.weakness() == .09375f,
                "A day of fixed steps must halve all three wound scores");
        recovering.advance(600, {12, 1200}, true);
        require(recovering.healthState().injuries().empty(), "Sleeping must complete recovery at twice the rate");
        for (float invalid : {0.f, -1.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
            require(player.applyDamage(invalid, Part::Head) == 0 && player.health() == .875f, "Invalid damage must preserve health");
        viewer::PlayerVitals birds;
        birds.attributes().setHealth(2.f);
        birds.birdContact(7, Part::LeftWrist);
        const auto& scrape = birds.healthState().injuries().front();
        require(scrape.type() == viewer::InjuryType::Abrasion && !birds.bleeding() &&
                birds.healthState().takePainkiller(),
                "A fresh bird abrasion can receive pain relief without needing a dressing");
        birds.birdContact(7, Part::Head);
        require(birds.healthState().injuries().size() == 1 && scrape.bodyPart() == Part::LeftWrist &&
                std::abs(birds.health() - 1.96f) < 1e-6f && std::abs(scrape.pain() - .02f) < 1e-6f &&
                birds.healthState().feltPain(scrape) == 0 &&
                std::abs(scrape.originalDamage() - .02f) < 1e-6f && scrape.weakness() == 0,
                "Each hit costs one percent of base health and preserves treatment on the first wound");
        viewer::PlayerVitals bleeding;
        bleeding.applyDamage(.02f, Part::LeftFoot);
        const auto hitEvents = bleeding.damageEvents();
        const auto beforeBleeding = bleeding.health();
        bleeding.advance(10, {12, 1200}, true);
        require(bleeding.health() < beforeBleeding && bleeding.damageEvents() == hitEvents,
                "Blood loss must lower health without producing another direct-hit event");
        require(bleeding.healthState().injuries().back().type() == viewer::InjuryType::BloodLoss &&
                bleeding.healthState().injuries().back().pain() == 0 && bleeding.healthState().injuries().back().weakness() == 0,
                "Systemic blood loss must not produce additional limb pain or weakness");
        bleeding.applyDamage(.01f, Part::RightFoot);
        require(bleeding.damageEvents() == hitEvents + 1, "A new attack during bleeding must produce a direct-hit event");
        const auto other = player;
        require(player.applyDamage(std::numeric_limits<float>::max(), Part::Head) == .875f && player.health() == 0 &&
                player.healthState().injuries().size() == 2 && player.healthState().injuries().back().pain() == 1 &&
                player.healthState().injuries().back().weakness() == 1, "Overkill must cap damage, pain and weakness");
        require(player.applyDamage(.1f, Part::Head) == 0 && player.healthState().injuries().size() == 2 && !player.bleeding(), "Depleted players cannot receive more wounds or emit scent");
        require(other.health() == .875f && other.weariness() == 0, "Players have independent health ownership");
        viewer::PlayerVitals many;
        for (int hit = 0; hit < static_cast<int>(Part::None); ++hit) {
            const auto part = static_cast<Part>(hit);
            many.applyDamage(.001f, part);
            const auto& wound = many.healthState().injuries().back();
            require(wound.type() == viewer::InjuryType::Cut && wound.bodyPart() == part,
                    "Every body location must survive direct damage without rerolling");
        }
        viewer::PlayerVitals sturdy;
        sturdy.attributes().setHealth(2);
        sturdy.attributes().setPainTolerance(.5f);
        require(&sturdy.attributes() == &sturdy.healthState().attributes(),
                "Vitals and medical records must share one authoritative attribute owner");
        require(sturdy.health() == 2 && sturdy.applyDamage(.5f, Part::LeftAnkle) == .5f && sturdy.health() == 1.5f &&
                sturdy.healthState().injuries().at(0).damage() == .25f &&
                sturdy.healthState().injuries().at(0).pain() == .75f && sturdy.healthState().injuries().at(0).weakness() == .375f,
                "Base health must scale all wound scores without pre-applying pain tolerance");
        require(sturdy.applyDamage(10, Part::UpperTorso) == 1.5f && sturdy.health() == 0,
                "Overkill must still deplete a player with increased base health");
        std::cout << "Player vitals injury tests passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
