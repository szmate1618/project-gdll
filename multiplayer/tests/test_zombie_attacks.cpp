#include "starting_items.hpp"
#include "vehicle_access_fixture.hpp"
#include "zombie_active_attack_fixture.hpp"
#include "zombie_replication_fixture.hpp"
#include "ragdoll_pose_codec.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace multiplayer;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void openScene(Scene& scene, bool perception = true) {
    viewer::Model model;
    viewer::Primitive ground;
    for (const glm::vec3 point : {glm::vec3(-100, 0, -100), {-100, 0, 100},
                                  {100, 0, 100}, {100, 0, -100}}) {
        viewer::Vertex vertex;
        vertex.position = point;
        ground.vertices.push_back(vertex);
    }
    ground.indices = {0, 1, 2, 0, 2, 3};
    model.primitives.push_back(std::move(ground));
    viewer::DrawInstance draw;
    draw.name = "terrain";
    model.draws.push_back(draw);
    model.boundsMin = {-100, 0, -100};
    model.boundsMax = {100, 8, 100};
    scene.model = std::move(model);
    scene.doors = std::make_unique<viewer::DoorLayer>(std::vector<viewer::DoorPanel>{}, scene.physics);
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model, std::vector<viewer::TrunkCollider>{}, scene.doors.get());
    scene.collision->setBoxes(scene.boxes.get());
    scene.collision->setVehicles(scene.vehicles.get());
    scene.spawnEye = {0, 1.7f, 0};
    scene.spawnOrientation = {-90, 0};
    scene.vehicles->add({60, .68f, 60}); // Prevent a fallback car near the attack fixture.

    // A tiny authored left/right swing exercises the baked-animation contact
    // path without depending on downloaded meshes. Local +Z faces the player.
    auto& asset = scene.zombies.assets.emplace_back();
    asset.skeleton.resize(2);
    asset.skeleton[0].name = "bip L Hand"; asset.skeleton[1].name = "bip R Hand";
    for (bool right : {false, true}) {
        viewer::BakedAnimationClip clip;
        clip.duration = 1; clip.frameCount = 5; clip.loop = false;
        for (auto point : {glm::vec3(-.4f, 1, -.1f), {-.4f, 1, 0}, {0, 1, 1.1f},
                           {.4f, 1, .1f}, {-.4f, 1, -.1f}}) {
            if (right) point.x = -point.x;
            clip.boneFrames.push_back(glm::translate(glm::mat4(1), right ? glm::vec3(0) : point));
            clip.boneFrames.push_back(glm::translate(glm::mat4(1), right ? point : glm::vec3(0)));
        }
        (right ? asset.attackRightClip : asset.attackLeftClip) = clip;
    }
    viewer::ZombieInstance zombie;
    zombie.restRoot = zombie.restTransform = zombie.transform =
        glm::translate(glm::mat4(1), glm::vec3(0, 0, -1));
    scene.zombies.instances.push_back(zombie);
    scene.zombies.setPerceptionEnabled(perception);
    scene.zombies.rebuildSpatialIndex();
}

Snapshot wire(const Snapshot& snapshot) {
    const auto bytes = encode(snapshot);
    return std::get<Snapshot>(decode(bytes.data(), bytes.size()));
}

const PlayerState& playerState(const Snapshot& snapshot, std::uint32_t id) {
    const auto found = std::find_if(snapshot.players.begin(), snapshot.players.end(),
        [&](const auto& player) { return player.id == id; });
    require(found != snapshot.players.end(), "Snapshot omitted a joined player");
    return *found;
}

void escapedRagdollIsRetiredByServer(const Options& options) {
    Scene scene(options);
    openScene(scene,false);
    World world(scene);
    require(scene.zombies.knockDown(0,{},0),"Server escape fixture must activate");
    // Trigger the loaded scene's cutoff directly. A horizontal launch can
    // settle before the edge of this 200 m floor because of damping.
    scene.zombies.translateRagdoll(0,{0,scene.model.boundsMin.y-20.f,0});
    world.step();
    require(scene.zombies.instances[0].removed && scene.zombies.ragdollCount()==0,
            "Authoritative server must retire an escaped ragdoll using its loaded scene height");
}

void dogHitFeedback(const Options& options) {
    Scene scene(options); openScene(scene, false); World world(scene);
    const auto id = world.join();
    auto& asset = scene.dogs.assets.emplace_back(); asset.duration = 1; asset.frameCount = 2;
    asset.attackLeftClip = viewer::BakedAnimationClip{"attack", 1, 2, 2, {}, false};
    scene.dogs.assetBounds.push_back({{-.2f, 0, -.6f}, {.2f, .9f, .6f}});
    scene.dogs.instances.emplace_back();
    const auto feet = world.players().at(id).controller.feet();
    scene.dogs.instances[0].root = scene.dogs.instances[0].transform =
        glm::translate(glm::mat4(1), feet + glm::vec3(0, 0, -.8f));
    scene.dogs.rebuildSpatialIndex();
    for (int tick = 0; tick < 90 && world.players().at(id).combatFeedback.receivedHits == 0; ++tick) world.step();
    const auto state = wire(world.snapshot(id)).players[0];
    require(state.health < 1 && state.combatFeedback.receivedHits == 1 && state.combatFeedback.receivedDirection.z > 0,
            "A real dog bite must publish directional feedback to its victim");
    require(state.medical && state.medical->injuries().size() == 1, "The victim must receive one bite wound");
    const auto& wound = state.medical->injuries().front();
    require((wound.bodyPart() == viewer::InjuryBodyPart::LeftKnee || wound.bodyPart() == viewer::InjuryBodyPart::RightKnee) &&
            wound.type() == viewer::InjuryType::Puncture && wound.cause() == viewer::InjuryCause::DogBite &&
            wound.modifiers().bleeding &&
            std::abs(wound.pain() - .40f) < .0001f && std::abs(wound.weakness() - .25f) < .0001f &&
            std::abs(state.movement.injuryMovement.speed - .90f) < .0001f,
            "A knee-height bite must replicate location, scores and the associated movement penalty");
}

void voluntaryTuck(const Options& options) {
    Scene scene(options);
    openScene(scene,false);
    World world(scene);
    const auto id = world.join();
    const auto& player = world.players().at(id);
    Command command;
    const auto step = [&] {
        ++command.sequence;
        const auto packet = encode(Commands{{command}});
        world.submit(id,std::get<Commands>(decode(packet.data(),packet.size())));
        world.step();
    };
    command.movement.crouch = true;
    for (int i=0;i<30;++i) step();
    command.movement.curl = true;
    command.left = true;
    for (int i=0;i<60;++i) step();
    // Drain the server's startup input buffer before checking the last acknowledgement.
    for (int i=0; i<4 && player.resolved<command.sequence; ++i) world.step();
    const auto state = wire(world.snapshot(id)).players.front();
    require(state.physical && player.resolved==command.sequence && !player.shots &&
            glm::distance(state.physical->eye(),player.controller.eyePosition()) < .01f,
            "The server must publish a physical pose while acknowledging input without firing");
    command.left = command.movement.crouch = command.movement.curl = false;
    for (int i=0;i<200;++i) step();
    const auto recovered = wire(world.snapshot(id)).players.front();
    require(!recovered.physical && recovered.movement.grounded && recovered.movement.stance==viewer::PlayerStance::Standing &&
            !recovered.damageEvents,"Releasing Ctrl during a tuck must return to standing without injury");
}

void landingInjuries(const Options& options) {
    for (const bool fracture : {false, true}) {
        Scene scene(options);
        scene.dayNight.dayLengthSeconds = 0;
        openScene(scene, false);
        World world(scene);
        const auto id = world.join();
        auto& player = const_cast<ServerPlayer&>(world.players().at(id));
        player.controller.teleport({0, fracture ? 6.f : 3.f, 0});
        for (int tick = 0; tick < 120; ++tick) world.step();
        const auto state = wire(world.snapshot(id)).players.front();
        require(state.medical && state.damageEvents == 1 && state.medical->injuries().size() == 1 &&
                !state.medical->bleeding() && state.movement.injuryMovement.speed < 1,
                "The server must apply one nonbleeding leg injury and report the resulting limp");
        const auto& wound = state.medical->injuries().front();
        require(wound.type() == (fracture ? viewer::InjuryType::Fracture : viewer::InjuryType::Sprain) &&
                wound.cause() == (fracture ? viewer::InjuryCause::SevereFall : viewer::InjuryCause::HardLanding) &&
                wound.bodyPart() == (fracture ? viewer::InjuryBodyPart::RightLowerLeg : viewer::InjuryBodyPart::RightAnkle) &&
                wound.modifiers().swelling, "The owner must receive the correct landing injury");

        const auto ids = test::startingItems(scene.initialInventory, player.inventory);
        Command treatment; treatment.sequence = 1;
        viewer::InventoryDragAction action;
        action.kind = viewer::InventoryDragActionKind::TreatInjury;
        action.injury = wound.id();
        action.item = ids.at("splints");
        treatment.inventoryActions.push_back(action);
        world.submit(id, Commands{{treatment}});
        world.step();
        const auto splinted = wire(world.snapshot(id)).players.front();
        require(splinted.movement.injuryMovement.speed > state.movement.injuryMovement.speed &&
                splinted.movement.injuryMovement.speed < 1 && player.inventory.quantity(ids.at("splints")) == 1,
                "A splint alone should ease the limp without eliminating all penalties");
        ++treatment.sequence;
        treatment.inventoryActions.clear();
        for (const auto& item : {ids.at("painkillers"), ids.at("bandages"), ids.at("splints")}) {
            action.item = item;
            action.injury = action.item == ids.at("painkillers") ? 0 : wound.id();
            treatment.inventoryActions.push_back(action);
        }
        world.submit(id, Commands{{treatment}});
        world.step();
        const auto after = wire(world.snapshot(id)).players.front();
        require(after.medical && after.medical->injuries().size() == 1 &&
                player.inventory.quantity(ids.at("splints")) == 1 && player.inventory.quantity(ids.at("painkillers")) == 2 &&
                player.inventory.quantity(ids.at("bandages")) == 4 && after.damageEvents == 1 &&
                after.movement.injuryMovement.speed > splinted.movement.injuryMovement.speed,
                "Only effective treatments should consume supplies and relieve the limp");
        const auto& treated = after.medical->injuries().front();
        require(treated.id() == wound.id() && treated.cause() == wound.cause() &&
                std::abs(treated.weakness() - wound.weakness() * (fracture ? .4f : .25f)) < .0001f &&
                treated.pain() == wound.pain() &&
                std::abs(after.medical->feltPain(treated) - std::max(0.f, wound.pain() - .2f)) < .0001f,
                "Treatment should reach the owner with the correct relief exactly once");
    }

    Scene scene(options);
    scene.dayNight.dayLengthSeconds = 0;
    openScene(scene,false);
    World world(scene);
    const auto id = world.join();
    auto& player = const_cast<ServerPlayer&>(world.players().at(id));
    player.controller.teleport({0,7,0});
    bool physical = false;
    for (int tick=0; tick<120; ++tick) {
        world.step();
        physical |= player.fall.active();
    }
    const auto state = wire(world.snapshot(id)).players.front();
    require(physical && state.damageEvents==1 && state.medical && state.medical->injuries().size()==2 &&
            std::abs(state.health-.79f)<.01f, "The server must charge one landing across both legs");
    for (const auto& wound : state.medical->injuries())
        require(wound.cause()==viewer::InjuryCause::SevereFall && wound.type()==viewer::InjuryType::Fracture &&
                (wound.bodyPart()==viewer::InjuryBodyPart::LeftLowerLeg ||
                 wound.bodyPart()==viewer::InjuryBodyPart::RightLowerLeg),
                "The owner must receive only the legs that absorbed the landing");
}

void guardedAttack(const Options& options) {
    const auto trial = [&](float yaw, bool guard) {
        Scene scene(options);
        scene.dayNight.dayLengthSeconds = 0;
        openScene(scene,false);
        World world(scene);
        const auto id = world.join();
        Command c;
        c.movement.yawDegrees = yaw;
        c.slot = viewer::punchSlot;
        c.guard = guard;
        const auto step = [&] {
            ++c.sequence;
            world.submit(id, Commands{{c}});
            world.step();
        };
        for (int n=0; n<600 && !world.players().at(id).body.enabled(); ++n) step();
        for (int n=0; n<12; ++n) step();
        const auto raised = wire(world.snapshot(id)).players.front();
        require(raised.melee.enabled && (raised.melee.guard > .99f) == guard,
                "Guard input did not reach the replicated arms");
        scene.zombies.setPerceptionEnabled(true);
        for (int n=0; n<180 && world.players().at(id).vitals.health() == 1; ++n) step();
        const auto snapshot = wire(world.snapshot(id));
        const auto& p = snapshot.players.front();
        const bool blocked = guard && yaw == -90;
        require(p.health < 1 && p.combatFeedback.deflections == (blocked ? 1u : 0u) &&
                p.combatFeedback.receivedHits == (blocked ? 0u : 1u),
                "A front guard must deflect once, while an unguarded or rear hit must sway");
        require(p.medical && p.medical->injuries().size() == 1, "A swipe must create one medical record");
        const auto& wound = p.medical->injuries().front();
        require((wound.bodyPart() == viewer::InjuryBodyPart::LeftForearm) == blocked &&
                std::abs(wound.pain() - (blocked ? .09f : .30f)) < .0001f &&
                std::abs(wound.weakness() - (blocked ? 0.f : .15f)) < .0001f &&
                wound.type() == (blocked ? viewer::InjuryType::Bruise : viewer::InjuryType::Cut) &&
                wound.cause() == (blocked ? viewer::InjuryCause::Block : viewer::InjuryCause::ZombieStrike) &&
                wound.modifiers().bleeding == !blocked,
                "Only a successful guard should redirect this left-side contact and reduce its severity");
        if (blocked) {
            require(p.melee.outcome == viewer::PunchOutcome::block && p.melee.recoil > .8f &&
                    p.movement.exertion.stamina < raised.movement.exertion.stamina - .039f,
                    "Guard contact lost its recoil or stamina cost");
            require(std::any_of(snapshot.sounds.begin(),snapshot.sounds.end(),[](const auto& event) {
                return event.kind == SoundKind::impact && event.impact.material == viewer::AcousticMaterial::soft;
            }), "Block did not produce confirmed impact audio");
        }
        return 1.f - p.health;
    };
    const float full = trial(-90,false);
    require(std::abs(trial(-90,true) - .30f * full) < .0001f &&
            std::abs(trial(90,true) - full) < .0001f,
            "Guard mitigated the wrong incoming damage");
}

void stationaryHitsAndIndependentHealth(const Options& options) {
    Scene scene(options);
    scene.dayNight.dayLengthSeconds = 0; // Isolate attack damage from medical time progression.
    openScene(scene);
    World world(scene);
    const auto target = world.join(), other = world.join();
    require(world.players().at(target).vitals.health() == 1.f &&
            world.players().at(other).vitals.health() == 1.f,
            "Each joined player must start with 1.0 health");

    int firstHit = -1;
    for (int tick = 0; tick < 180; ++tick) {
        world.step();
        if (world.players().at(target).vitals.health() < 1.f) {
            firstHit = tick;
            break;
        }
    }
    require(firstHit >= 0, "A nearby stationary player must receive a zombie attack");
    require(std::abs(world.players().at(target).vitals.health() - .9f) < .0001f,
            "A stationary player must take one base-damage hit, including contact-clipped lunges");
    require(world.players().at(other).vitals.health() == 1.f,
            "A hit must affect only the player whose body was contacted");
    require(world.players().at(target).combatFeedback.receivedHits == 1 &&
            glm::length(world.players().at(target).combatFeedback.receivedDirection) > .001f &&
            world.players().at(other).combatFeedback.receivedHits == 0,
            "A successful zombie hit must notify only its victim with a strike direction");

    for (int tick = 0; tick < 10; ++tick) {
        world.step();
        require(std::abs(world.players().at(target).vitals.health() - .9f) < .0001f,
                "Contact and recovery must not repeat damage within one attack");
    }
    bool repeated = false;
    for (int tick = 0; tick < 180; ++tick) {
        world.step();
        if (world.players().at(target).vitals.health() < .9f - .0001f) {
            repeated = true;
            break;
        }
    }
    require(repeated && std::abs(world.players().at(target).vitals.health() - .8f) < .0001f,
            "A recovered zombie must eventually attack again for exactly one further base hit");
    require(world.players().at(other).vitals.health() == 1.f,
            "Repeated attacks must preserve the other player's independent health");

    const auto snapshot = wire(world.snapshot(other));
    require(playerState(snapshot, target).combatFeedback.receivedHits == 2,
            "Repeated authoritative hits must survive the snapshot round trip");
    require(playerState(snapshot, target).health == world.players().at(target).vitals.health() &&
            std::abs(playerState(snapshot, target).health - .8f) < .0001f &&
            playerState(snapshot, other).health == 1.f,
            "Authoritative snapshots must preserve the real attack outcome and independently owned health");
}

void disabledPerceptionStopsDamage(const Options& options) {
    Scene scene(options);
    scene.dayNight.dayLengthSeconds = 0; // Observe attack events without ongoing wound effects.
    openScene(scene, false);
    World world(scene);
    const auto player = world.join();
    for (int tick = 0; tick < 180; ++tick) {
        world.step();
        require(world.players().at(player).vitals.health() == 1.f && scene.zombies.attackHits().empty(),
                "Disabling perception must suppress attack creation and damage events");
    }
    scene.zombies.setPerceptionEnabled(true);
    for (int tick = 0; tick < 180 && world.players().at(player).vitals.health() == 1.f; ++tick)
        world.step();
    const float health = world.players().at(player).vitals.health();
    require(health < 1.f, "Reenabling perception must restore attacking");
    scene.zombies.setPerceptionEnabled(false);
    for (int tick = 0; tick < 180; ++tick) {
        world.step();
        require(world.players().at(player).vitals.health() == health && scene.zombies.attackHits().empty(),
                "Disabling an active attacker must not leave queued or repeated hits");
    }
}

void livingPhysicalAttackReplication(const Options& options) {
    Scene scene(options), client(options);
    openScene(scene); openScene(client, false);
    scene.zombies.assets[0] = zombie_attack_fixture::humanoid();
    client.zombies.assets[0] = zombie_attack_fixture::humanoid();
    // The synthetic rig's straight arm reaches 66 cm from its shoulder.
    // Use the same 85 cm target distance as its focused physical-contact test.
    for (auto* layer : {&scene.zombies, &client.zombies}) {
        auto& instance = layer->instances[0];
        instance.transform = instance.restRoot = instance.restTransform =
            glm::translate(glm::mat4(1), glm::vec3(0, 0, -.85f));
    }
    scene.zombies.rebuildSpatialIndex(); client.zombies.rebuildSpatialIndex();
    World world(scene);
    const auto player = world.join();
    Snapshots playback;
    test_replication::installSetups(playback, client, scene);
    bool displayed = false, recovered = false, restarted = false;
    std::uint32_t firstRevision = 0;
    std::uint64_t lastPoseTick = 0;
    std::optional<CorpsePose> firstPose, laterPose;
    std::optional<Snapshot> laterMotion;
    int delivered = 0;
    for (int tick = 1; tick <= 220; ++tick) {
        world.step();
        if (tick % 3) continue;
        const double now = tick / 60.;
        const auto snapshot = test_replication::readySnapshot(world, player);
        for (const auto& motion : snapshot.zombies)
            if (firstPose && motion.activeAttackRevision > firstPose->activeAttackRevision) laterMotion = snapshot;
        playback.push(wire(snapshot), now);
        if (const auto pose = world.nextPose(player)) {
            require(pose->activeAttackRevision != 0 && !scene.zombies.instances[0].ragdoll,
                "Replication mislabeled a living attack as a corpse");
            if (lastPoseTick) require(pose->tick - lastPoseTick >= 3, "Nearby living physical poses exceeded twenty Hz");
            lastPoseTick = pose->tick;
            if (!firstPose) firstPose = *pose;
            else if (pose->activeAttackRevision > firstPose->activeAttackRevision) laterPose = *pose;
            world.poseSent(player, *pose);
            auto packed = *pose;
            packed.compact = compactRagdollPose(scene.zombies.assets[0], packed);
            require(packed.compact.has_value(), "Living physical attacks bypassed joint compression");
            const auto bytes = encode(packed);
            playback.pushPose(client, std::get<CorpsePose>(decode(bytes.data(), bytes.size())), now);
            world.acknowledgePose(player, {pose->id, pose->version});
            ++delivered;
        }
        playback.apply(client, now);
        const auto& replica = client.zombies.instances[0];
        require(!replica.ragdoll && client.zombies.ragdollCount() == 0,
            "A replicated physical attacker entered the corpse population");
        if (replica.activeRagdoll) {
            require(!replica.physicsRagdoll && replica.ragdollBones.size() == 15,
                "Client must render the authoritative physical palette without a second local rig");
            if (!firstRevision) firstRevision = replica.attackRevision;
            restarted |= replica.attackRevision != firstRevision;
            displayed = true;
        } else if (displayed && !replica.attackClip) recovered = true;
    }
    require(displayed && recovered && restarted && delivered > 50,
        "Physical attack replication failed to start, recover or start a fresh epoch");
    require(world.players().at(player).vitals.health() < 1,
        "Authoritative physical hands failed to injure the player");
    require(firstPose && laterPose && laterMotion, "Attack epoch fixtures missing");
    Scene delayedClient(options); openScene(delayedClient, false);
    delayedClient.zombies.assets[0] = zombie_attack_fixture::humanoid();
    delayedClient.zombies.rebuildSpatialIndex();
    Snapshots delayed;
    test_replication::installSetups(delayed, delayedClient, scene);
    delayed.push(wire(*laterMotion), 5);
    delayed.pushPose(delayedClient, *firstPose, 5); // Old reliable transfer, newer motion already received.
    delayed.apply(delayedClient, 5);
    require(!delayedClient.zombies.instances[0].activeRagdoll && !delayedClient.zombies.instances[0].removed,
        "A delayed old swing replaced a new attack's baked fallback");
    delayed.pushPose(delayedClient, *laterPose, 5.1);
    delayed.apply(delayedClient, 5.1);
    require(delayedClient.zombies.instances[0].activeRagdoll && !delayedClient.zombies.instances[0].ragdoll,
        "A matching attack epoch could not replace the fallback after an old transfer");
}

void backlogVelocityMeasuresTheWholeTick(const Options& options) {
    Scene scene(options);
    openScene(scene, false);
    World world(scene);
    const auto player = world.join();
    world.step();
    world.step();
    const auto& beforePlayer = world.players().at(player);
    const auto before = beforePlayer.controller.feet();
    Command right;
    right.sequence = 1;
    right.slot = static_cast<std::uint8_t>(beforePlayer.weapons.slot());
    right.movement.yawDegrees = -90;
    right.movement.right = 1;
    right.movement.run = true;
    auto forward = right;
    forward.sequence = 2;
    forward.movement.right = 0;
    forward.movement.forward = 1;
    auto third = right;
    third.sequence = 3;
    auto fourth = right;
    fourth.sequence = 4;
    world.submit(player, Commands{{right, forward, third, fourth}});
    world.step();
    const auto& after = world.players().at(player);
    require(after.resolved == 2, "The velocity fixture must consume two queued commands in one server tick");
    const auto measured = (after.controller.feet() - before) / tickSeconds;
    const auto lastSubstep = after.controller.movementState().horizontalVelocity;
    // The first half moves right; the second brakes rightward momentum and
    // accelerates forward. Their average must differ from the final velocity,
    // independently of the configured acceleration strength.
    require(measured.x > 0 && measured.x > lastSubstep.x && measured.z > lastSubstep.y && measured.z < 0 &&
            glm::length(glm::vec2(measured.x, measured.z)) < glm::length(lastSubstep),
            "The backlog fixture must accelerate from rest through both input directions during the tick");
    require(glm::distance(after.velocity, measured) < .0001f,
            "Attack damage must use full-tick player velocity rather than only the last input substep");
    require(glm::length(glm::vec2(after.velocity.x, after.velocity.z)) <= after.controller.config().runSpeed + .0001f,
            "Draining queued inputs must not inflate player velocity beyond actual running speed");
}

void occupiedWindow(const Options& options) {
    Scene scene(options);
    openScene(scene,false);
    const auto enter = vehicle_fixture::approach(scene,1);
    World world(scene);
    const auto player = world.join();
    vehicle_fixture::walk(world,player,enter);
    auto& cars = *scene.vehicles;
    using Part = viewer::VehiclePart;
    cars.movePanel(0,Part::FrontRight,0);
    require(playerState(world.snapshot(player),player).seat == 1, "Window fixture failed to board the passenger");
    const auto car = cars.pose(0).chassis;
    const auto feet = car.center + glm::vec3(3,-viewer::vehiclePivotHeight,0);
    auto& z = scene.zombies.instances.front();
    z.transform = z.restTransform = z.restRoot =
        glm::rotate(glm::translate(glm::mat4(1),feet),-glm::half_pi<float>(),glm::vec3(0,1,0));
    scene.zombies.rebuildSpatialIndex();
    scene.zombies.setPerceptionEnabled(true);
    int swings = 0, brokenAt = 0;
    for (int tick = 0; tick < 720; ++tick) {
        const auto swinging = z.attackClip != 0;
        world.step();
        if (!swinging && z.attackClip) ++swings;
        if (!brokenAt && cars.panels(0).brokenPane(Part::RightGlass)) {
            brokenAt = swings;
            require(swings >= 3, "Passenger pane broke without repeated attacks");
            const auto update = wire(world.snapshot(player));
            require(update.vehicles.at(0).panels.brokenPane(Part::RightGlass), "Broken glass did not replicate");
        }
        if (world.players().at(player).vitals.health() < 1.f) {
            require(brokenAt && swings > brokenAt, "Passenger took damage through intact glass or the breaking blow");
            return;
        }
    }
    throw std::runtime_error("No passenger hit after " + std::to_string(swings) +
                             " swings, glass broke on swing " + std::to_string(brokenAt));
}

void vehicleExitDoesNotBecomeImpactVelocity(const Options& options) {
    Scene scene(options);
    openScene(scene, false);
    const auto enter = vehicle_fixture::approach(scene,1);
    World world(scene);
    const auto player = world.join();
    vehicle_fixture::walk(world,player,enter);
    const auto seated = world.snapshot(player);
    require(playerState(seated, player).vehicle == 0 && playerState(seated, player).seat == 1,
            "The exit-velocity fixture must occupy the parked passenger seat");
    require(glm::distance(world.players().at(player).velocity, scene.vehicles->velocity(0)) < .0001f,
            "Seated player velocity must describe the vehicle rather than the entry teleport");

    const auto before = world.players().at(player).controller.feet();
    const auto sequence = vehicle_fixture::leave(world,player,enter);
    const auto exited = world.snapshot(player);
    const auto& after = world.players().at(player);
    require(after.resolved == sequence && playerState(exited, player).vehicle == noVehicle,
            "Walking out must exit the parked car");
    require(glm::distance(after.controller.feet(), before) > .5f,
            "The exit fixture must actually reposition the player away from the seat");
    require(glm::length(after.velocity) < .05f,
            "A stationary vehicle exit must not turn seat repositioning into damaging relative velocity");
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "Expected test map");
        Options options;
        options.map = argv[1];
        options.zombieCount = 0;
        options.trees = options.forests = false;
        stationaryHitsAndIndependentHealth(options);
        guardedAttack(options);
        dogHitFeedback(options);
        voluntaryTuck(options);
        landingInjuries(options);
        escapedRagdollIsRetiredByServer(options);
        disabledPerceptionStopsDamage(options);
        livingPhysicalAttackReplication(options);
        backlogVelocityMeasuresTheWholeTick(options);
        occupiedWindow(options);
        vehicleExitDoesNotBecomeImpactVelocity(options);
        std::cout << "Multiplayer zombie attack authority, health and measured velocity passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Multiplayer zombie attack test failed: " << error.what() << '\n';
        return 1;
    }
}
