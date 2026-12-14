#include "fps_controller.hpp"
#include "physics_world.hpp"
#include "player_fighting.hpp"
#include "zombie_attack.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
using Part = InjuryBodyPart;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void locations() {
    FPSController player;
    auto state = player.movementState();
    state.feet = {175, 3, -120};
    state.bodyYawDegrees = -90;
    player.restoreMovement(state);
    const auto at = [&](glm::vec3 offset) { return playerHitLocation(playerHitPose(player), state.feet + offset); };
    require(at({0, 1.7f, -.3f}) == Part::Head && at({0, 1.35f, -.4f}) == Part::UpperTorso &&
            at({0, 1.12f, .4f}) == Part::LowerTorso && at({0, .94f, 0}) == Part::Pelvis,
            "Centered impacts must follow player height and world origin");
    require(at({0, 1.55f, -.4f}) == Part::Neck, "A swept hand at neck height must clear the chest");
    require(at({-.34f, 1.02f, 0}) == Part::LeftForearm && at({.34f, 1.34f, 0}) == Part::RightUpperArm,
            "Side contacts must identify separate arms");
    require(at({-.28f, .5f, 0}) == Part::LeftKnee && at({.26f, .31f, 0}) == Part::RightLowerLeg,
            "Leg contacts must retain side and height");
    state.bodyYawDegrees = 90;
    player.restoreMovement(state);
    require(at({-.28f, .5f, 0}) == Part::RightKnee, "Turning around must reverse the contacted side");
    state.bodyYawDegrees = 0;
    state.lean = 1;
    player.restoreMovement(state);
    require(at({0, 1.6f, .35f}) == Part::Head && at({0, .5f, -.22f}) == Part::LeftKnee,
            "Leaning must move the head without displacing the legs");
    state.lean = 0;
    state.posture = 1;
    player.restoreMovement(state);
    require(at({.25f, 1, 0}) == Part::Head && at({.29f, .25f, .12f}) == Part::RightKnee,
            "Crouched hits must follow the lower head and bent knees");
    state.posture = 2;
    player.restoreMovement(state);
    require(at({0, .4f, 0}) == Part::Head && at({-.32f, .46f, 0}) == Part::UpperTorso &&
            at({-.7f, .25f, 0}) == Part::Pelvis,
            "Prone contacts must run along the body behind its eye anchor");
}

void surfaceCoverage() {
    // Sample the hand center at first contact with the standard standing
    // capsule, including its rounded caps. No knowledge of landmark centers.
    std::array<bool, static_cast<std::size_t>(Part::None)> seen{};
    const PlayerHitPose pose;
    for (int cm = -10; cm <= 190; cm += 2) {
        const float y = cm * .01f;
        const float rise = y - glm::clamp(y, .3f, 1.5f);
        const float radius = std::sqrt(std::max(0.f, .16f - rise * rise));
        for (int angle = 0; angle < 360; angle += 5) {
            const float direction = glm::radians(float(angle));
            const auto part = playerHitLocation(pose, {radius * std::cos(direction), y, radius * std::sin(direction)});
            require(part < Part::None, "A strike cannot cause a systemic injury directly");
            seen[static_cast<std::size_t>(part)] = true;
        }
    }
    for (bool reached : seen) require(reached, "A medical region is unreachable from the collision surface");
}

void grazes() {
    FPSController player;
    PlayerVitals vitals;
    for (const ZombieAttackHit hit : {ZombieAttackHit{0, 0, .1f, {1, 0, 0}, {0, 1, -.3f}},
                                      ZombieAttackHit{0, 0, .04f, {0, 0, 1}, {0, 1, -.3f}}}) {
        require(receivePlayerHit(vitals, player, nullptr, playerHitPose(player), hit) == PlayerHitResult::hit,
                "A tangential sweep or weak lunge must still hurt");
        const auto& wound = vitals.healthState().injuries().back();
        require(wound.type() == InjuryType::Abrasion && wound.cause() == InjuryCause::ZombieGraze &&
                wound.pain() == wound.damage() && wound.weakness() == 0 && !vitals.bleeding(),
                "Grazes must leave superficial abrasions");
    }
    require(std::abs(vitals.health() - .91f) < 1e-6f, "Grazes must cap damage without amplifying weak hits");
}

void guardAndArms() {
    const auto world = std::make_shared<PhysicsWorld>();
    FPSController player;
    PlayerBody body(world, 1.7f);
    body.follow(player.eyePosition(), {0, 0, -1}, true);
    body.setGuard(true);
    for (int tick = 0; tick < 12; ++tick)
        world->step(1.f / 60, [&](float dt) { body.beforeStep(dt); }, [&](float) { body.afterStep(); });
    const auto pose = playerHitPose(player);
    PlayerVitals vitals;
    for (const bool right : {false, true}) {
        const auto fist = right ? PlayerBodyPart::rightFist : PlayerBodyPart::leftFist;
        const auto arms = body.pose();
        const glm::vec3 hand(arms.parts[static_cast<std::size_t>(fist)][3]);
        require(playerHitLocation(pose, hand, arms) == (right ? Part::RightHand : Part::LeftHand),
                "The actual raised hand must override the relaxed arm approximation");
        const ZombieAttackHit hit{0, 0, .1f, {0, 0, 1}, {right ? .14f : -.14f, .5f, -.33f}};
        require(receivePlayerHit(vitals, player, &body, pose, hit) == PlayerHitResult::blocked,
                "Raised guard must redirect an affordable front hit");
        const auto& wound = vitals.healthState().injuries().back();
        require(wound.bodyPart() == (right ? Part::RightForearm : Part::LeftForearm) &&
                std::abs(wound.damage() - .03f) < 1e-6f && std::abs(wound.pain() - .09f) < 1e-6f &&
                wound.type() == InjuryType::Bruise && wound.cause() == InjuryCause::Block &&
                wound.weakness() == 0 && !wound.modifiers().bleeding && !vitals.bleeding(),
                "Only the nearer forearm must take a reduced nonbleeding bruise");
    }
    PlayerVitals defended;
    const ZombieAttackHit light{0, 0, .07f, {0, 0, 1}, {-.14f, .5f, -.33f}};
    require(receivePlayerHit(defended, player, &body, pose, light) == PlayerHitResult::blocked &&
            std::abs(defended.health() - .985f) < 1e-6f &&
            defended.healthState().injuries().front().type() == InjuryType::Bruise,
            "Blocking a graze must reduce the already capped damage and redirect it to a bruise");
    PlayerVitals birdVictim;
    require(receiveBirdHits(birdVictim, player, body, {{{-.25f, .5f, -.3f}, 1}, {{.25f, .5f, -.3f}, 1}}) &&
            birdVictim.damageEvents() == 2 && birdVictim.healthState().injuries().size() == 1 &&
            birdVictim.healthState().injuries()[0].bodyPart() == Part::LeftKnee &&
            birdVictim.healthState().injuries()[0].cause() == InjuryCause::BirdPass &&
            std::abs(birdVictim.health() - .98f) < 1e-6f && !birdVictim.bleeding(),
            "Multiple hits must extend a single nonbleeding abrasion at first contact");
    require(receiveBirdHits(birdVictim, player, body, {{{.25f, .5f, -.3f}, 2}}) &&
            birdVictim.healthState().injuries().size() == 2 &&
            birdVictim.healthState().injuries()[1].bodyPart() == Part::RightKnee,
            "A later pass must start a fresh abrasion");
    const ZombieAttackHit rear{0, 0, .1f, {0, 0, -1}, {-.12f, .5f, .27f}};
    require(receivePlayerHit(vitals, player, &body, pose, rear) == PlayerHitResult::hit &&
            vitals.healthState().injuries().back().bodyPart() == Part::LeftKnee &&
            vitals.healthState().injuries().back().type() == InjuryType::Cut &&
            vitals.healthState().injuries().back().cause() == InjuryCause::ZombieStrike && vitals.bleeding(),
            "Rear hits must bypass the raised guard");
    player.spendCombatStamina(player.exertion().stamina);
    const ZombieAttackHit front{0, 0, .1f, {0, 0, 1}, {.12f, .5f, -.27f}};
    require(receivePlayerHit(vitals, player, &body, pose, front) == PlayerHitResult::hit &&
            vitals.healthState().injuries().back().bodyPart() == Part::RightKnee &&
            vitals.damageEvents() == 4 && std::abs(vitals.health() - .74f) < 1e-6f,
            "Exhaustion must suppress both guard mitigation and redirection");
}
} // namespace

int main() {
    try {
        locations();
        surfaceCoverage();
        grazes();
        guardAndArms();
        std::cout << "Player hit location tests passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
