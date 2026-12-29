#include "box_layer.hpp"
#include "collision_world.hpp"
#include "fps_controller.hpp"
#include "physics_world.hpp"
#include "player_fighting.hpp"
#include "zombie_attack.hpp"

#include <box3d/box3d.h>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
using Part = InjuryBodyPart;
constexpr glm::vec3 forward{0, 0, -1};

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void near(float actual, float expected, const char* message) {
    require(std::abs(actual - expected) < .00001f, message);
}

void locationsAndHealing() {
    for (bool right : {false, true}) {
        const auto check = [&](Part part, float strength, float recovery, float cost) {
            PlayerHealth health;
            health.addInjury({part, InjuryType::Bruise, .01f, 0, 1});
            const auto arms = playerInjuryArms(health);
            const auto& affected = arms.arm(right);
            const auto& other = arms.arm(!right);
            near(affected.punchStrength(), strength, "Wrong strength for injured region");
            near(affected.returnTimeScale(), recovery, "Wrong return time for injured region");
            near(affected.blockStamina(), cost, "Wrong guard cost for injured region");
            require(other.punchStrength() == 1 && other.returnTimeScale() == 1 && other.blockStamina() == .04f,
                    "Unilateral injury penalized the other arm");
        };
        check(right ? Part::RightHand : Part::LeftHand, .5f, 1, .04f);
        check(right ? Part::RightWrist : Part::LeftWrist, .5f, 1, .04f);
        check(right ? Part::RightForearm : Part::LeftForearm, 1, 1, .08f);
        check(right ? Part::RightElbow : Part::LeftElbow, 1, 2, .04f);
        check(right ? Part::RightUpperArm : Part::LeftUpperArm, 1, 2, .04f);
        check(right ? Part::RightShoulder : Part::LeftShoulder, 1, 2, .04f);
        check(right ? Part::RightKnee : Part::LeftKnee, 1, 1, .04f);
    }

    PlayerHealth health;
    health.attributes().setPainTolerance(1);
    health.addInjury({Part::LeftHand, InjuryType::Bruise, .1f, .8f});
    health.addInjury({Part::LeftWrist, InjuryType::Sprain, .1f, .1f, .5f});
    health.addInjury({Part::LeftForearm, InjuryType::Bruise, .1f, .1f, .8f});
    health.addInjury({Part::LeftForearm, InjuryType::Bruise, .1f, .1f, .6f});
    health.addInjury({Part::RightElbow, InjuryType::Sprain, .1f, .1f, .7f});
    auto arms = playerInjuryArms(health);
    near(arms.left.punchStrength(), .7f, "Worst adjusted pain should limit overlapping wounds");
    near(arms.left.blockStamina(), .08f, "Repeated injuries must cap the block cost");
    health.advance(600, {12, 1200}, false);
    arms = playerInjuryArms(health);
    near(arms.left.punchStrength(), .8f, "Slower healing of the sprained wrist must now limit the punch");
    near(arms.left.blockStamina(), .068f, "Healing must lift the forearm cost cap");
    near(arms.right.returnTimeScale(), 1.56f, "Healing must shorten recovery");
    health.advance(1200, {12, 1200}, true);
    arms = playerInjuryArms(health);
    require(arms.left.punchStrength() == 1 && arms.left.blockStamina() == .04f && arms.right.returnTimeScale() == 1,
            "Sleep healing must restore both arms");
}

struct Fighter {
    std::shared_ptr<PhysicsWorld> world = std::make_shared<PhysicsWorld>();
    FPSController player;
    PlayerBody body{world, 1.7f};
    PlayerVitals vitals;
    Fighter() { body.follow(player.eyePosition(), forward, true); }
    void step() {
        world->step(PhysicsWorld::fixedStepSeconds, [&](float dt) { body.beforeStep(dt); },
                    [&](float) { body.afterStep(); });
    }
};

void punches() {
    const Model model;
    const CollisionWorld scene(model);
    {
        Fighter f;
        MeleeCombat combat(f.world);
        f.vitals.healthState().addInjury({Part::RightHand, InjuryType::Bruise, .01f, 1});
        auto state = f.player.movementState();
        state.exertion.stamina = .031f;
        f.player.restoreMovement(state);
        require(startPlayerPunch(f.player, f.body, combat, forward, scene, PunchStyle::straight, f.vitals.healthState()) &&
                !f.body.pose().nextRight && f.player.exertion().load > 0,
                "Low stamina blocked an injured hand");
        near(f.player.exertion().stamina,0,"Low stamina punch left a negative balance");
        near(f.player.exertion().strain,.0004f,"A punch must convert only the shortfall to strain");
    }
    {
        Fighter f;
        MeleeCombat combat(f.world);
        auto state = f.player.movementState();
        state.exertion.stamina = 0;
        state.exertion.strain = 1;
        f.player.restoreMovement(state);
        const MeleeStrain maximum(state.exertion,42), half({.5f,.5f},42), tired({0,0},42);
        near(maximum.speed,.76f,"Exhaustion and strain must leave an attack usable");
        near(tired.speed,.88f,"Empty stamina alone must slow the punch");
        near(maximum.wristRisk,.03f,"Exhaustion must compound an already strained wrist's risk");
        near(tired.wristRisk,0,"Low stamina without accumulated strain must not bruise the wrist");
        near(half.wristRisk,.005f,"Wrist risk should grow quadratically");
        require(glm::distance(maximum.aim(forward),forward) > .01f &&
                glm::distance(maximum.aim(forward),forward) < .196f,"Strained punch aim error outside cone");
        unsigned seed = 0;
        while (seed < 1000 && MeleeStrain::sample(seed+3) >= maximum.wristRisk) ++seed;
        require(seed < 1000 && startPlayerPunch(f.player,f.body,combat,forward,scene,PunchStyle::leftHook,
                f.vitals.healthState(),seed),"Strained hook failed");
        const auto& wounds = f.vitals.healthState().injuries();
        require(wounds.size()==1 && wounds.front().bodyPart()==Part::LeftWrist &&
                wounds.front().type()==InjuryType::Bruise,"Strained hook bruised the wrong wrist");
        const auto before = f.player.exertion().strain;
        require(!startPlayerPunch(f.player,f.body,combat,forward,scene,PunchStyle::leftHook,f.vitals.healthState(),seed)
                && f.player.exertion().strain==before && wounds.size()==1,"Rejected hook added strain or a wound");
    }
    const auto launch = [&](Part part, PunchStyle style, float muscle = 1.f) {
        Fighter f;
        f.vitals.attributes().setUpperBodyMuscleMass(muscle);
        MeleeCombat combat(f.world);
        f.vitals.healthState().addInjury({part, InjuryType::Bruise, .01f, 1});
        require(startPlayerPunch(f.player, f.body, combat, forward, scene, style, f.vitals.healthState()),
                "Injured player could not start a punch");
        const auto fist = style == PunchStyle::leftHook ? PlayerBodyPart::leftFist : PlayerBodyPart::rightFist;
        const auto v = b3Body_GetLinearVelocity(f.body.body(fist));
        return glm::length(glm::vec3(v.x, v.y, v.z));
    };
    for (auto style : {PunchStyle::straight, PunchStyle::rising, PunchStyle::rightHook, PunchStyle::leftHook}) {
        const bool left = style == PunchStyle::leftHook;
        const float base = launch(Part::Head, style);
        require(base > 0, "Healthy punch must launch");
        near(launch(Part::Head, style, .5f), base * .8660254f, "Minimum muscle mass must reduce launch speed");
        near(launch(Part::Head, style, 2.f), base * 1.2247449f, "Maximum muscle mass must raise launch speed");
        near(launch(left ? Part::LeftWrist : Part::RightWrist, style), base * .5f, "Wrong launch impulse");
        near(launch(left ? Part::RightHand : Part::LeftHand, style), base, "Healthy hand lost strength");
    }
    const auto impact = [&](Part part, float muscle = 1.f) {
        Fighter f;
        f.vitals.attributes().setUpperBodyMuscleMass(muscle);
        BoxLayer boxes(f.world);
        BoxSpawnMotion motion;
        motion.mass = 4;
        boxes.add(f.player.eyePosition() + glm::vec3(0, -.2f, -.55f), {1, 1, .08f}, motion);
        MeleeCombat combat(f.world);
        f.vitals.healthState().addInjury({part, InjuryType::Bruise, .01f, 1});
        require(startPlayerPunch(f.player, f.body, combat, forward, scene, PunchStyle::straight, f.vitals.healthState()),
                "Box impact fixture failed to launch");
        for (int i = 0; i < 20 && !f.body.outcomeEvents(); ++i) f.step();
        require(f.body.outcome() == PunchOutcome::obstacle, "Both hands must still reach a nearby box");
        return -boxes.velocity(0).z;
    };
    const float weak = impact(Part::RightHand);
    require(weak > 0 && weak < impact(Part::LeftHand), "Injured hand must transfer less momentum to a prop");
    require(impact(Part::Head, 2.f) > impact(Part::Head, .5f), "Stronger punches must transfer more momentum to a prop");
}

void recovery() {
    const auto readyTick = [](Part part) {
        Fighter f;
        f.vitals.healthState().addInjury({part, InjuryType::Bruise, .1f, 1});
        require(f.body.punch(forward, nullptr, PunchStyle::straight, playerInjuryArms(f.vitals.healthState())),
                "Recovery fixture failed to launch");
        for (int tick = 1; tick <= 90; ++tick) {
            f.step();
            require(f.body.canPunch() && !f.body.pose().nextRight, "Right arm recovery delayed the next left");
            if (f.body.canPunch(PunchStyle::rightHook)) return tick;
        }
        throw std::runtime_error("Injured arm never recovered");
    };
    const int base = readyTick(Part::Head);
    require(readyTick(Part::LeftShoulder) == base && readyTick(Part::RightElbow) > base + 10,
            "Only the selected arm's injury should delay reuse");
}

void blocking() {
    Fighter f;
    f.body.setGuard(true);
    for (int i = 0; i < 12; ++i) f.step();
    const auto hit = [&](float x) {
        const ZombieAttackHit swipe{0, 0, .1f, {0, 0, 1}, {x, .5f, -.33f}};
        return receivePlayerHit(f.vitals, f.player, &f.body, playerHitPose(f.player), swipe);
    };
    require(hit(-.14f) == PlayerHitResult::blocked, "First swipe should block");
    near(f.player.exertion().stamina, .96f, "A new wound cannot increase the cost of the same block");
    require(hit(-.14f) == PlayerHitResult::blocked, "Second swipe should block");
    near(f.player.exertion().stamina, .9164f, "Second swipe must use the previous wound");
    auto state = f.player.movementState();
    state.exertion.stamina = .045f;
    f.player.restoreMovement(state);
    setPlayerGuard(f.body, true, f.player.exertion().stamina, f.vitals.healthState());
    const auto events = f.body.outcomeEvents();
    const auto raised = f.body.pose();
    require(!f.body.block({0, 0, -1}, false) && f.body.pose().guardBreak == 0,
            "An unaffordable rear hit knocked a frontal guard aside");
    require(hit(-.14f) == PlayerHitResult::hit && f.body.outcomeEvents() == events &&
            f.vitals.healthState().injuries().back().bodyPart() == Part::LeftKnee,
            "An unaffordable block must not deflect, redirect or charge");
    near(f.player.exertion().stamina, .045f, "Failed guard spent stamina");
    near(f.vitals.health(), .84f, "Failed guard reduced the hit");
    const auto broken = f.body.presentationPose(f.vitals.healthState());
    require(broken.guardBreak == 1 && broken.guard == 1 && broken.parts == raised.parts,
            "Visual break changed the physical guard or failed to start");
    require(hit(.14f) == PlayerHitResult::blocked, "The other forearm must still be usable");
    require(f.body.pose().guardBreak == 0, "A new successful contact retained a broken guard");
    near(f.player.exertion().stamina, .005f, "Healthy block must charge the base cost");
    setPlayerGuard(f.body, true, .04f, f.vitals.healthState());
    for (int i = 0; i < 8; ++i) f.step();
    require(f.body.pose().guard == 0, "Two injured arms raised an unaffordable guard");
    const float settling = f.body.pose().guardBreak;
    require(settling > 0 && settling < 1, "Exhaustion did not ease out of a raised guard");
    for (int i = 0; i < 24; ++i) {
        setPlayerGuard(f.body, true, .04f, f.vitals.healthState());
        f.step();
    }
    require(f.body.pose().guardBreak == 0, "Holding guard while exhausted retriggered the break");
}

void presentation() {
    Fighter f;
    auto& health = f.vitals.healthState();
    health.addInjury({Part::LeftShoulder, InjuryType::Sprain, .1f, 0, 1});
    health.addInjury({Part::RightHand, InjuryType::Bruise, .1f, 0, .6f});
    const auto hurt = f.body.presentationPose(health);
    require(hurt.armInjury == glm::vec2(1, .6f) && hurt.parts == f.body.pose().parts,
            "Injury weights changed raw arm geometry");
    f.body.follow({}, forward, false);
    health.advance(1200, {12, 1200}, false);
    const auto healing = f.body.presentationPose(health);
    require(!healing.enabled && glm::distance(healing.armInjury, glm::vec2(.6f, 0)) < .001f,
            "A bruise should heal while the unequipped sprained arm still hangs lower");
    health.advance(900, {12, 1200}, true);
    require(f.body.presentationPose(health).armInjury == glm::vec2(0), "Healed arms stayed lowered");
}
} // namespace

int main() {
    try {
        locationsAndHealing();
        punches();
        recovery();
        blocking();
        presentation();
        std::cout << "Individual arm injury tests passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
