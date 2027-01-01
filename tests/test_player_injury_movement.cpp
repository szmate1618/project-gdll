#include "player_injury_movement.hpp"
#include "player_landing.hpp"
#include "player_vitals.hpp"
#include "camera_rig.hpp"

#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace viewer;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void near(float actual, float expected, const char* message) {
    require(std::abs(actual - expected) < .00001f, message);
}
Model floor() {
    Model model;
    Primitive primitive;
    for (const glm::vec3 position : {glm::vec3(-100, 0, -100), {-100, 0, 100},
                                    {100, 0, 100}, {100, 0, -100}}) {
        Vertex vertex; vertex.position = position; primitive.vertices.push_back(vertex);
    }
    primitive.indices = {0, 1, 2, 0, 2, 3};
    model.primitives.push_back(primitive);
    model.draws.push_back({0, glm::mat4(1), "terrain"});
    return model;
}
FPSController spawn(const CollisionWorld& world, const PlayerHealth& health, float stamina = 1) {
    FPSConfig config;
    config.exertion.runningDrain = config.exertion.strainRate = 0;
    FPSController player(config);
    require(player.spawn({0, 1.7f, 0}, world), "Fixture must spawn on flat ground");
    auto attributes = health.attributes(); attributes.setStaminaRegeneration(0);
    player.setMovementAttributes(attributes);
    player.setMovementHealth(health);
    auto state = player.movementState(); state.exertion.stamina = stamina; player.restoreMovement(state);
    return player;
}
void bodyPartsAndAggregation() {
    const InjuryBodyPart left[] = {InjuryBodyPart::LeftFoot, InjuryBodyPart::LeftAnkle,
        InjuryBodyPart::LeftLowerLeg, InjuryBodyPart::LeftKnee, InjuryBodyPart::LeftUpperLeg, InjuryBodyPart::LeftHip};
    const InjuryBodyPart right[] = {InjuryBodyPart::RightFoot, InjuryBodyPart::RightAnkle,
        InjuryBodyPart::RightLowerLeg, InjuryBodyPart::RightKnee, InjuryBodyPart::RightUpperLeg, InjuryBodyPart::RightHip};
    for (int part = 0; part < static_cast<int>(InjuryBodyPart::None); ++part) {
        const auto bodyPart = static_cast<InjuryBodyPart>(part);
        bool leftLeg = false, rightLeg = false;
        for (const auto legPart : left) leftLeg |= bodyPart == legPart;
        for (const auto legPart : right) rightLeg |= bodyPart == legPart;
        PlayerHealth health;
        health.addInjury({bodyPart, InjuryType::Bruise, .01f, 0, 1});
        const auto movement = playerInjuryMovement(health);
        near(movement.speed, leftLeg || rightLeg ? .75f : 1.f, "Only leg parts may reduce movement speed");
        near(movement.forwardAcceleration, leftLeg || rightLeg ? .5f : 1.f, "Either leg must affect forward acceleration");
        near(movement.leftAcceleration, rightLeg ? .5f : 1.f, "Only right-leg injuries may reduce left acceleration");
        near(movement.rightAcceleration, leftLeg ? .5f : 1.f, "Only left-leg injuries may reduce right acceleration");
    }
    PlayerHealth health;
    health.attributes().setPainTolerance(.5f);
    health.addInjury({InjuryBodyPart::LeftAnkle, InjuryType::Sprain, .01f, .9f, .2f});
    health.addInjury({InjuryBodyPart::LeftFoot, InjuryType::Cut, .01f, .2f, .7f});
    health.addInjury({InjuryBodyPart::RightKnee, InjuryType::Bruise, .01f, .4f, .3f});
    auto movement = playerInjuryMovement(health);
    near(movement.speed, .8f, "Largest pain must be reduced by tolerance/5 before dividing by four");
    near(movement.forwardAcceleration, .6f, "Acceleration must divide the same adjusted pain by two");
    near(movement.rightAcceleration, .6f, "Pain and weakness from different left-leg injuries must be compared independently");
    near(movement.leftAcceleration, .85f, "The opposite leg's weaker injury must retain its own acceleration penalty");
    health.addInjury({InjuryBodyPart::LeftAnkle, InjuryType::Bruise, .01f, .7f, .5f});
    movement = playerInjuryMovement(health);
    near(movement.speed, .8f, "Multiple injuries must use maxima without adding penalties");
    health.addInjury({InjuryBodyPart::RightHip, InjuryType::Fracture, .01f, 0, .9f});
    movement = playerInjuryMovement(health);
    near(movement.speed, .775f, "Weakness must win when worse than pain");
    near(movement.forwardAcceleration, .55f, "Forward and backward acceleration must use the worse leg");
    near(movement.leftAcceleration, .55f, "Right-leg weakness must limit left acceleration");

    PlayerHealth tolerant;
    tolerant.attributes().setPainTolerance(1);
    tolerant.addInjury({InjuryBodyPart::LeftFoot, InjuryType::Cut, .01f, .1f, 0});
    near(playerInjuryMovement(tolerant).speed, 1, "Pain below tolerance/5 must clamp to zero penalty");
    near(playerInjuryMovement(tolerant).rightAcceleration, 1, "Pain tolerance must never grant an acceleration boost");
}
void combatRecovery() {
    PlayerVitals player;
    player.attributes().setPainTolerance(1);
    player.applyDamage(.1f, InjuryBodyPart::LeftKnee);
    auto& health = player.healthState();
    const auto movement = playerInjuryMovement(health);
    near(movement.speed, .9625f, "At full tolerance a 10% wound's weakness must still limit speed");
    near(movement.leftAcceleration, 1, "The healthy right leg must retain its acceleration");
    near(movement.rightAcceleration, .925f, "The left leg must limit rightward acceleration");
    require(health.bandage(health.injuries().front().id()), "The test wound must be treatable");
    player.advance(1200, {12, 1200}, false);
    near(playerInjuryMovement(health).rightAcceleration, .9625f, "Partial healing must ease the movement penalty");
    player.advance(1200, {12, 1200}, false);
    near(playerInjuryMovement(health).rightAcceleration, 1, "Full healing must restore normal acceleration");
}
void speedsAndStamina(const CollisionWorld& world) {
    PlayerHealth health;
    health.addInjury({InjuryBodyPart::LeftKnee, InjuryType::Sprain, .01f, 0, .8f});
    auto player = spawn(world, health, 0);
    near(player.movementSpeed(), 2.4f, "Leg weakness must reduce walking speed");
    near(player.movementSpeed(true), 4.8f, "The worse injury must win over stamina without multiplying penalties");
    near(player.movementSpeed(true, -1, 0), 3.6f, "Backward speed must use both legs");
    near(player.movementSpeed(true, 0, 1), 4.2f, "Rightward speed must include the injured left leg");
    near(player.movementSpeed(true, 0, -1), 4.2f, "Leftward speed must include the injured left leg");
    FPSInput input; input.forward = 1; input.yawDegrees = 0; input.run = true;
    player.update(1.f / 120, input, world);
    near(player.movementState().horizontalVelocity.x, .034f, "Stamina must win when worse than the injury acceleration penalty");

    PlayerHealth mild;
    mild.addInjury({InjuryBodyPart::RightFoot, InjuryType::Cut, .01f, .2f, .1f});
    auto tired = spawn(world, mild, 0);
    near(tired.movementSpeed(true), 5.04f, "Stamina must win when worse than injury speed penalties");
    auto fresh = spawn(world, health);
    fresh.update(1.f / 120, input, world);
    near(fresh.movementState().horizontalVelocity.x, .048f, "Injury acceleration must win over healthy stamina");

    for (const auto stance : {PlayerStance::Crouched, PlayerStance::Prone}) {
        auto state = player.movementState(); state.stance = state.takeoffStance = stance;
        player.restoreMovement(state);
        near(player.movementSpeed(true), stance == PlayerStance::Crouched ? 1.2f : .6f,
             "Injury penalties must also apply to crouching and crawling");
    }
}
void directionalAcceleration(const CollisionWorld& world) {
    for (const bool injuredLeft : {false, true}) {
        PlayerHealth health;
        health.addInjury({injuredLeft ? InjuryBodyPart::LeftKnee : InjuryBodyPart::RightKnee, InjuryType::Sprain, .01f, 0, 1});
        for (const float yaw : {0.f, 37.f, 90.f}) {
            const float radians = glm::radians(yaw);
            const glm::vec2 forward(std::cos(radians), std::sin(radians));
            const glm::vec2 right(-forward.y, forward.x);
            for (const float direction : {-1.f, 1.f}) {
                auto player = spawn(world, health);
                FPSInput input; input.yawDegrees = yaw; input.right = direction;
                player.update(1.f / 120, input, world);
                const bool useInjury = injuredLeft == (direction > 0);
                near(glm::dot(player.movementState().horizontalVelocity, right), direction * (useInjury ? .04f : .08f),
                     "Lateral acceleration must use the opposite leg relative to the current camera yaw");
                near(glm::dot(player.movementState().horizontalVelocity, forward), 0, "Strafing must not inject forward movement");
            }
        }
    }
    PlayerHealth health;
    health.addInjury({InjuryBodyPart::LeftFoot, InjuryType::Cut, .01f, 0, 1});
    auto player = spawn(world, health);
    FPSInput input; input.forward = 1; input.right = -1; input.yawDegrees = 0;
    player.update(1.f / 120, input, world);
    near(player.movementState().horizontalVelocity.x, .028284272f, "Diagonal forward acceleration must share effort at its injured rate");
    near(player.movementState().horizontalVelocity.y, -.056568544f, "Diagonal left acceleration must share effort at its healthy rate");
    auto state = player.movementState(); state.horizontalVelocity = {0, .24f}; player.restoreMovement(state);
    input.forward = input.right = 0;
    player.update(1.f / 120, input, world);
    near(player.movementState().horizontalVelocity.y, .08f, "Braking rightward momentum uses leftward force from the right leg");
    state = player.movementState(); state.horizontalVelocity = {0, -.24f}; player.restoreMovement(state);
    player.update(1.f / 120, input, world);
    near(player.movementState().horizontalVelocity.y, -.16f, "Braking leftward momentum must retain double the injured rightward acceleration");
}
void landingCurve() {
    using Part = InjuryBodyPart;
    const auto loss = [](float speed, Part part, bool roll=false) {
        PlayerVitals player;
        LandingImpact hit{speed,roll};
        hit.add(part,1);
        player.applyLanding(hit);
        return 1 - player.health();
    };
    const auto leg = Part::LeftLowerLeg;
    near(loss(8,leg), .075f, "Keep ordinary sprain damage");
    near(loss(9,leg), .09f, "Keep ordinary sprain damage up to 9 m/s");
    require(loss(9.99f,leg) > .179f && loss(9.99f,leg) < .18f,
            "Changing from a sprain to a fracture must not add a damage step");
    for (const auto part : {leg, Part::UpperTorso, Part::Head}) {
        near(loss(11.49f,part), .2098f, "Approach to the physics handoff");
        near(loss(11.50f,part), .21f, "All postures must meet at the handoff");
        near(loss(11.51f,part), .2102f, "Ragdoll entry must preserve the slope of damage");
    }
    near(loss(15,leg), .3045f, "Feet first");
    near(loss(15,Part::Pelvis), .31675f, "Torso first");
    near(loss(15,Part::Head), .3535f, "Head first");
    near(loss(15,Part::UpperTorso,true), .286125f, "Rolling distributes the impact");
    near(loss(15,Part::Head,true), .3535f, "A roll cannot protect a direct head hit");
    float previous = 0;
    for (int i=700; i<=3000; ++i) {
        const float damage = loss(i*.01f,leg);
        require(damage >= previous, "Higher impact speed must never reduce damage");
        previous = damage;
    }
}

void sharedLanding() {
    using Part = InjuryBodyPart;
    PlayerVitals light;
    LandingImpact feet{7};
    feet.add(Part::LeftLowerLeg,1);
    feet.add(Part::RightLowerLeg,1);
    require(light.applyLanding(feet) && light.healthState().injuries().size()==2,
            "A two-foot landing at the sprain threshold must affect both ankles");
    for (const auto& injury : light.healthState().injuries())
        require(injury.type()==InjuryType::Sprain && injury.damage()==.03f,
                "The legs should split the sprain damage");

    PlayerVitals player;
    player.attributes().setHealth(2);
    LandingImpact hit{15};
    hit.add(Part::LeftLowerLeg,30);
    hit.add(Part::RightLowerLeg,23);
    hit.add(Part::LeftLowerLeg,37);
    hit.add(Part::RightForearm,10);
    hit.add(Part::Head,1); // A light brush should not create a head wound.
    require(player.applyLanding(hit) && player.damageEvents()==1 && !player.bleeding(),
            "One touchdown across multiple contacts must produce one damage event");
    near(player.health(),1.391f,"The load shares must spend the same fraction of base health once");
    const auto& wounds = player.healthState().injuries();
    require(wounds.size()==3,"Only load-bearing contacts should leave wounds");
    const auto check = [&](Part site, InjuryType type, float damage) {
        const auto found = std::find_if(wounds.begin(),wounds.end(),[&](const auto& wound) {
            return wound.bodyPart()==site && wound.type()==type && wound.modifiers().swelling;
        });
        require(found!=wounds.end(),"Missing localized landing injury");
        near(found->damage(),damage,"Contact impulses must set each wound's share");
    };
    check(Part::LeftLowerLeg, InjuryType::Fracture, .204015f);
    check(Part::RightAnkle, InjuryType::Sprain, .070035f);
    check(Part::RightForearm, InjuryType::BluntTrauma, .03045f);

    PlayerVitals mixed;
    LandingImpact side{15};
    side.add(Part::LeftWrist,1);
    side.add(Part::Head,1);
    require(mixed.applyLanding(side),"A fall onto the upper body must injure it");
    near(mixed.health(),.671f,"Use the load-weighted sensitivity once for a mixed landing");
    const auto& arms = mixed.healthState().injuries();
    require(arms.size()==2 && arms[0].bodyPart()==Part::LeftWrist && arms[0].type()==InjuryType::Fracture &&
            arms[1].bodyPart()==Part::Head && arms[1].type()==InjuryType::BluntTrauma &&
            playerInjuryMovement(mixed.healthState()).speed==1,
            "A hands-and-head landing must not invent a leg wound");
    side.speed = 40;
    require(mixed.applyLanding(side) && mixed.health()==0 && mixed.damageEvents()==2 && arms.size()==4 &&
            !mixed.applyLanding(side),"A split lethal landing must exhaust the remaining health exactly once");
    near(arms[2].damage(),arms[3].damage(),"Overkill must preserve the load distribution");
}

void landings(const CollisionWorld& world) {
    using Part = InjuryBodyPart;
    PlayerVitals limits;
    require(!receivePlayerLanding(limits, {6.99f, false}) && receivePlayerLanding(limits, {7, true}) &&
            receivePlayerLanding(limits, {10, false}), "Impact thresholds must be inclusive");
    near(limits.health(), .76f, "Threshold impacts must cost 6% and 18% of base health");
    const auto& injuries = limits.healthState().injuries();
    require(injuries[0].bodyPart() == Part::LeftAnkle && injuries[1].bodyPart() == Part::RightLowerLeg,
            "The side of impact must select the injured leg");

    PlayerVitals sturdy;
    sturdy.attributes().setHealth(2);
    require(!receivePlayerLanding(sturdy, {std::numeric_limits<float>::infinity(), true}) &&
            receivePlayerLanding(sturdy, {20, false}) && sturdy.health() < 1,
            "An extreme fall must be able to exceed half of the base pool");
    near(sturdy.health(), .951f, "The walking path must also use the high-speed curve");
    for (int rate : {30, 60, 144}) {
        for (float height : {2.f, 3.f, 6.f}) {
            FPSController player;
            player.teleport({0, height, 0});
            PlayerVitals vitals;
            FPSInput input;
            input.right = height == 3 ? -1 : 1;
            int touchdowns = 0;
            for (int frame = 0; frame < 2 * rate; ++frame) {
                const auto impact = player.update(1.f / rate, input, world);
                if (impact.speed > 0) ++touchdowns;
                receivePlayerLanding(vitals, impact);
            }
            require(touchdowns == 1 && vitals.damageEvents() == (height > 2 ? 1u : 0u),
                    "A drop must report one touchdown across physics substeps at any frame rate");
            if (height == 2) continue;
            const auto& wound = vitals.healthState().injuries().front();
            const bool fracture = height == 6;
            require(wound.bodyPart() == (fracture ? Part::RightLowerLeg : Part::LeftAnkle) &&
                    wound.type() == (fracture ? InjuryType::Fracture : InjuryType::Sprain) &&
                    wound.modifiers().swelling && !vitals.bleeding(), "A hard landing must injure the landing leg");
            player.setMovementHealth(vitals.healthState());
            require(player.movementState().injuryMovement.speed < 1, "The landing injury must impair movement");
        }
    }
    auto player = spawn(world, {});
    FPSInput input; input.jump = true;
    const auto jump = player.update(1, input, world);
    PlayerVitals jumper;
    require(jump.speed > 0 && !receivePlayerLanding(jumper, jump), "A normal jump must be safe");
    player.teleport({0, 3, 0});
    require(receivePlayerLanding(jumper, player.update(1, {}, world)) && player.update(1, {}, world).speed == 0,
            "A hard landing early in a long frame must survive later substeps exactly once");

    CameraRig rig(world, {-100, 0, -100}, {100, 10, 100}, 1);
    rig.camera().setPosition({0, 4.7f, 0});
    require(rig.update(1, 0, 0, 0, false, false).speed == 0 && rig.enterWalking(),
            "Free flight must produce no landing events");
    const auto fall = rig.update(1, 0, 0, 0, false, false);
    require(fall.speed >= 7 && fall.speed < 10 && rig.player().grounded(),
            "Switching to walking above the floor must forward the real touchdown to standalone gameplay");
}
void ownershipAndRestore(const CollisionWorld& world) {
    PlayerVitals vitals;
    vitals.healthState().addInjury({InjuryBodyPart::RightAnkle, InjuryType::Sprain, .01f, 1, .4f});
    vitals.healthState().attributes().setPainTolerance(.5f);
    vitals.applyDamage(.1f, InjuryBodyPart::RightForearm);
    near(vitals.healthState().health(), .89f, "Combat damage and medical records must share one health owner");
    require(vitals.healthState().injuries().size() == 2, "Combat damage must retain existing injuries");
    auto player = spawn(world, vitals.healthState());
    const auto checkpoint = player.movementState();
    FPSController restored; restored.restoreMovement(checkpoint);
    FPSInput input; input.right = -1; input.yawDegrees = 37;
    for (int tick = 0; tick < 90; ++tick) {
        player.update(1.f / 120, input, world); restored.update(1.f / 120, input, world);
    }
    require(player.feet() == restored.feet() && player.movementState().horizontalVelocity == restored.movementState().horizontalVelocity,
            "Movement restore must retain injury penalties for deterministic replay");
    for (const float invalid : {-1.f, 0.f, 1.01f, std::numeric_limits<float>::quiet_NaN()}) {
        auto bad = player.movementState(); bad.injuryMovement.leftAcceleration = invalid;
        bool rejected = false;
        try { player.restoreMovement(bad); } catch (const std::invalid_argument&) { rejected = true; }
        require(rejected, "Restore must reject invalid injury movement multipliers");
    }
    CameraRig rig(world, {-100, 0, -100}, {100, 5, 100}, 1);
    rig.setMovementHealth(vitals.healthState());
    require(rig.enterWalking(glm::vec3(0, 1.7f, 0)), "Camera fixture must enter walking");
    near(rig.player().movementSpeed(), 2.325f, "Entering walking mode must preserve injury penalties");
    rig.enterFreeFly();
    require(rig.enterWalking(glm::vec3(2, 1.7f, 0)), "Camera fixture must reenter walking");
    near(rig.player().movementSpeed(), 2.325f, "Recreating the controller must not clear injuries");
}
} // namespace

int main() {
    try {
        const auto model = floor(); const CollisionWorld world(model);
        bodyPartsAndAggregation(); combatRecovery(); speedsAndStamina(world); directionalAcceleration(world);
        landingCurve(); sharedLanding(); landings(world); ownershipAndRestore(world);
        std::cout << "Player injury movement tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Player injury movement test failed: " << error.what() << '\n';
        return 1;
    }
}
