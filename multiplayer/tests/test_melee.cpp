#include "vehicle_access_fixture.hpp"
#include "melee_grip.hpp"
#include "inventory/item_config.hpp"
#include "client/snapshots.hpp"
#include "client/punch_prediction.hpp"
#include "player_body_pose.hpp"
#include "box_layer.hpp"
#include "zombie_replication_fixture.hpp"
#include "swing_movement.hpp"
#include "crafted_swing.hpp"
#include "melee_thrust.hpp"
#include "../../tests/sword_fixture.hpp"
#include <box3d/box3d.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace multiplayer;
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
bool equipForMelee(ServerPlayer& player, const viewer::Item& tool) {
    // Replace the spare tool in the fixture, preserving the rest of the loadout.
    const auto& items = player.inventory.items();
    const auto axe = std::find_if(items.begin(), items.end(), [](const auto& entry) {
        return entry.second.prototype() == "reference_axe";
    });
    if (axe == items.end()) return false;
    const auto placement = player.inventory.placements().at(axe->first);
    auto& drag = player.inventoryDrag;
    return drag.pickUp(axe->first) && drag.release() && player.inventory.insert(tool,0,placement) &&
        player.weapons.equipCrafted(player.inventory,tool.id());
}
template<class F> void rejects(F f,const char* message) {
    bool rejected=false;
    try { f(); } catch (const std::exception&) { rejected=true; }
    require(rejected,message);
}
Snapshot wire(const Snapshot& s) {
    const auto bytes=encode(s);
    return std::get<Snapshot>(decode(bytes.data(),bytes.size()));
}
void openScene(Scene& scene) {
    viewer::Model model; viewer::Primitive p;
    for (const glm::vec3 point : {glm::vec3(-100,0,-100),{-100,0,100},{100,0,100},{100,0,-100}}) {
        viewer::Vertex v; v.position=point; p.vertices.push_back(v);
    }
    p.indices={0,1,2,0,2,3}; model.primitives.push_back(p);
    viewer::DrawInstance draw; draw.name="terrain"; model.draws.push_back(draw);
    model.boundsMin={-100,0,-100}; model.boundsMax={100,8,100}; scene.model=std::move(model);
    scene.doors=std::make_unique<viewer::DoorLayer>(std::vector<viewer::DoorPanel>{},scene.physics);
    scene.collision=std::make_unique<viewer::CollisionWorld>(scene.model);
    scene.collision->setBoxes(scene.boxes.get()); scene.collision->setVehicles(scene.vehicles.get());
    scene.spawnEye={0,1.7f,0}; scene.spawnOrientation={-90,0};
    scene.vehicles->add({60,.68f,60}); // Keep the spawn clear and prevent the fallback car.
    viewer::AnimatedModel asset; asset.model=viewer::BoxLayer::unitCube(); asset.model.draws.emplace_back();
    for (auto& v : asset.model.primitives[0].vertices) v.position=v.position*glm::vec3(.45f,1.8f,.32f)+glm::vec3(0,.9f,0);
    asset.model.boundsMin={-.225f,0,-.16f}; asset.model.boundsMax={.225f,1.8f,.16f};
    scene.zombies.assets.push_back(std::move(asset));
    for (float x : {0.f,1.f}) {
        viewer::ZombieInstance zombie;
        zombie.restRoot=zombie.restTransform=zombie.transform=glm::translate(glm::mat4(1),{x,0,-.78f});
        scene.zombies.instances.push_back(zombie);
    }
    scene.zombies.setPerceptionEnabled(false); scene.zombies.rebuildSpatialIndex();
}
Command fists(std::uint64_t sequence,bool left=false) {
    Command c; c.sequence=sequence; c.slot=static_cast<std::uint8_t>(viewer::punchSlot);
    c.movement.yawDegrees=-90; c.left=left; return c;
}
void poseProtocol() {
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::PlayerBody body(physics,1.7f); body.follow({0,1.7f,0},{0,0,-1},true);
    body.follow({.1f,1.7f,0},{1,0,0},true);
    require(glm::distance(body.eyePosition(),glm::vec3(0,1.7f,0))<.00001f,
            "Following a future translated/turned eye must retain the solved aim origin until physics advances");
    body.follow({0,1.7f,0},{0,0,-1},true);
    body.punch({0,0,-1});
    PlayerState player; player.id=1; player.slot=static_cast<std::uint8_t>(viewer::punchSlot); player.melee=body.pose();
    Snapshot s; s.players.push_back(player);
    const auto copy=wire(s).players[0];
    require(copy.melee.enabled && copy.melee.striking==2 && copy.melee.eye==player.melee.eye,
            "Melee wire format lost physical body parts or hand state");
    for (std::size_t p=0;p<copy.melee.parts.size();++p)
        for (int c=0;c<4;++c) require(glm::length(copy.melee.parts[p][c]-player.melee.parts[p][c])<1e-5f,
                "Physical box TRS changed the transmitted pose");
    auto bad=s; bad.players[0].melee.parts[0][0].x=0;
    rejects([&]{encode(bad);},"Degenerate body pose was accepted");
    bad=s; bad.players[0].melee.parts[0][0].w=1;
    rejects([&]{encode(bad);},"Projective body pose was accepted");
    bad=s; bad.players[0].melee.striking=4;
    rejects([&]{encode(bad);},"Invalid punching hand was accepted");
    bad=s; bad.players[0].melee.returning=2;
    rejects([&]{encode(bad);},"A hand cannot strike and retract simultaneously");
    bad=s; bad.players[0].melee.styles[1]=viewer::PunchStyle::leftHook;
    rejects([&]{encode(bad);},"Wrong-handed hook accepted");
    bad=s; bad.players[0].melee.styles[0]=viewer::PunchStyle::leftHook;
    rejects([&]{encode(bad);},"Idle hand retained a hook");
    bad=s; bad.players[0].melee.styles[1]=static_cast<viewer::PunchStyle>(255);
    rejects([&]{encode(bad);},"Unknown punch style accepted");
    bad=s; bad.players[0].melee.ready=3;
    rejects([&]{encode(bad);},"Striking hand reported as ready");
    bad=s; bad.players[0].punchSequence=1; bad.players[0].punchTick=1;
    rejects([&]{encode(bad);},"Confirmation ahead of server accepted");
    bad=s; bad.tick=9; bad.players[0].punchSamples.hands=4;
    rejects([&]{encode(bad);},"Unknown intermediate hand accepted");
    bad.players[0].punchSamples.hands=1;
    bad.players[0].punchSamples.between[0][0].fist.x=4;
    rejects([&]{encode(bad);},"Oversized intermediate fist accepted");
    bad=s; bad.players[0].melee.guard=1.1f;
    rejects([&]{encode(bad);},"Invalid raised guard accepted");
    bad=s; bad.players[0].melee.guardBreak=-.01f;
    rejects([&]{encode(bad);},"Negative guard break accepted");
    bad=s; bad.players[0].melee={}; bad.players[0].melee.armInjury.x=1.01f;
    rejects([&]{encode(bad);},"Oversized free arm weight accepted");
    bad.players[0].melee.armInjury = {.33f, .8f};
    const auto freeArms = wire(bad).players.front().melee;
    require(!freeArms.enabled && glm::distance(freeArms.armInjury, bad.players[0].melee.armInjury) < .003f,
            "Unequipped arm weights did not round-trip");
    bad=s; bad.players[0].melee.outcome=static_cast<viewer::PunchOutcome>(127);
    rejects([&]{encode(bad);},"Unknown punch result accepted");
    bad=s; bad.players[0].slot=0;
    rejects([&]{encode(bad);},"A firearm-equipped player published a melee body");
    bad=s; bad.players[0].vehicle=0; bad.players[0].seat=0;
    rejects([&]{encode(bad);},"A seated player published a melee body");
    auto bytes=encode(s); bytes[4]=11;
    rejects([&]{decode(bytes.data(),bytes.size());},"Old protocol accepted melee state");
    const auto valid=encode(s);
    for (std::size_t n=0;n<bytes.size();++n) {
        rejects([&]{decode(valid.data(),n);},"Truncated melee pose was accepted");
    }
    Snapshot full; full.vehicles.resize(maxVehicles); full.zombies.resize(maxZombieUpdatesPerSnapshot);
    full.doors.resize(maxDoors); full.boxes.resize(maxBoxes); full.players.resize(maxPlayers,player);
    for (std::size_t i=0;i<full.vehicles.size();++i) full.vehicles[i].id=static_cast<std::uint32_t>(i);
    for (std::size_t i=0;i<full.zombies.size();++i) full.zombies[i].id=static_cast<std::uint32_t>(i);
    for (std::size_t i=0;i<full.doors.size();++i) full.doors[i].id=static_cast<std::uint32_t>(i);
    for (std::size_t i=0;i<full.boxes.size();++i) full.boxes[i].id=static_cast<std::uint32_t>(i);
    for (std::size_t i=0;i<full.players.size();++i) full.players[i].id=static_cast<std::uint32_t>(i+1);
    require(encode(full).size()<=maxMessageBytes && wire(full).players.size()==maxPlayers,
            "Eight physical players with the full fleet exceeded the bounded snapshot budget");
}
void authoritativeHits(const Options& options) {
    Scene scene(options); openScene(scene); World world(scene);
    const auto first=world.join(),second=world.join();
    for (auto id : {first,second}) world.submit(id,Commands{{fists(1)}});
    for (int tick=0;tick<600 && (world.players().at(first).weapons.slot()!=viewer::punchSlot ||
                               world.players().at(second).weapons.slot()!=viewer::punchSlot);++tick) world.step();
    require(world.players().at(first).weapons.slot()==viewer::punchSlot && world.players().at(second).weapons.slot()==viewer::punchSlot,
            "Both players must finish putting away their weapons before punching");
    for (std::uint64_t sequence=2;sequence<=91;++sequence) {
        for (auto id : {first,second}) {
            auto command=fists(sequence,true); command.reload=sequence==40;
            world.submit(id,Commands{{command}}); world.submit(id,Commands{{command}});
        }
        world.step();
    }
    require(world.players().at(first).shots==1 && world.players().at(second).shots==1,
            "Holding or resending a punch generated duplicate actions");
    const auto& a = scene.zombies.instances[0];
    const auto& b = scene.zombies.instances[1];
    require(scene.zombies.ragdollCount()==0 && a.attackRevision==1 && b.attackRevision==1 &&
            !a.hasPhysicalPose() && !b.hasPhysicalPose(),
            "Both clients' zombies must recover from one hit even with perception disabled");
    auto snapshot=wire(test_replication::readySnapshot(world, first));
    require(snapshot.players[0].combatFeedback.meleeHits==1 && snapshot.players[1].combatFeedback.meleeHits==1,
            "Confirmed punch feedback must be owned independently and must not replay retransmitted inputs");
    require(snapshot.players[0].melee.enabled && snapshot.players[1].melee.enabled && snapshot.zombies.size()==2 &&
            !snapshot.zombies[0].dead && !snapshot.zombies[1].dead &&
            !snapshot.zombies[0].activeAttackRevision && !snapshot.zombies[1].activeAttackRevision,
            "Recovered zombies must resume ordinary living snapshots");
    for (auto id : {first,second}) world.submit(id,Commands{{fists(92)}});
    world.step();
    for (auto id : {first,second}) world.submit(id,Commands{{fists(93,true)}});
    world.step();
    for (int n=0;n<8 && (world.players().at(first).resolved<93 || world.players().at(second).resolved<93);++n) world.step();
    snapshot=wire(world.snapshot(second));
    require(world.players().at(first).shots==2 && world.players().at(second).shots==2 && (snapshot.players[0].melee.striking|snapshot.players[0].melee.returning)==1 &&
            (snapshot.players[1].melee.striking|snapshot.players[1].melee.returning)==1 && scene.zombies.ragdollCount()==0,
            "Fresh punches must alternate hands without killing either target");
    for (int n=0;n<24 && (!a.staggered() || !b.staggered());++n) world.step();
    require(a.staggered() && b.staggered() && a.attackRevision==2 && b.attackRevision==2,
            "A second punch after recovery must start a fresh stagger");
    const auto late=world.join();
    Scene client(options); openScene(client); Snapshots playback;
    test_replication::installSetups(playback, client, scene);
    const auto during = wire(test_replication::readySnapshot(world, late));
    require(during.zombies.size()==2 && !during.zombies[0].dead && !during.zombies[0].attackClip &&
            during.zombies[0].activeAttackRevision==2, "The late joiner received a corpse or a swing for a stagger");
    playback.push(during,0);
    for (int n=0;n<2;++n) {
        const auto pose=world.nextPose(late); require(pose.has_value(),"Late join lost a melee zombie pose");
        playback.pushPose(client,*pose,0); world.poseSent(late,*pose); world.acknowledgePose(late,{pose->id,pose->version});
    }
    playback.apply(client,0);
    require(playback.players()[0].melee.enabled && !client.zombies.instances[0].removed &&
            client.zombies.instances[0].staggered() && client.zombies.ragdollCount()==0,
            "Late client could not render a physical player and its struck zombie");
    const auto before=b3World_GetCounters(scene.physics->id()).bodyCount;
    world.leave(second);
    require(b3World_GetCounters(scene.physics->id()).bodyCount==before-int(viewer::playerBodyPartCount)-1,
            "Disconnect retained a player's physical bodies");
    auto interaction=fists(94,true); interaction.slot = static_cast<std::uint8_t>(viewer::handlingSlot);
    world.submit(first,Commands{{interaction}}); world.step();
    require(!wire(world.snapshot(first)).players[0].melee.enabled && world.players().at(first).shots==2,
            "Interaction mode left the physical fists enabled or punched");
    auto gun=fists(95); gun.slot=0; world.submit(first,Commands{{gun}}); world.step();
    require(!wire(world.snapshot(first)).players[0].melee.enabled,"Equipping a gun retained the fists body");
    for (int n=0;n<45;++n) world.step();
    playback.push(wire(world.snapshot(late)),1);
    playback.apply(client,1);
    for (const auto& z : client.zombies.instances)
        require(!z.removed && !z.hasPhysicalPose(), "A replica retained the punch pose after recovery");
}
void authoritativeKick(const Options& options) {
    Scene scene(options); openScene(scene); World world(scene);
    const auto id = world.join();
    const auto command = [](std::uint64_t sequence, bool held) {
        auto c = fists(sequence, held);
        c.slot = static_cast<std::uint8_t>(viewer::kickSlot);
        // Aim at the torso for the original push, then look down and turn away.
        c.pitch = sequence <= 2 ? -30.f : -80.f;
        if (sequence > 2) c.movement.yawDegrees = -45;
        return c;
    };
    world.submit(id, Commands{{command(1, false)}});
    const auto& player = world.players().at(id);
    for (int tick = 0; tick < 600 && player.weapons.slot() != viewer::kickSlot; ++tick) world.step();
    require(player.weapons.slot() == viewer::kickSlot && !player.shots, "Selecting Kick fired or failed to equip");
    const auto stamina = player.controller.exertion().stamina;
    for (std::uint64_t seq = 2; seq <= 8; ++seq) {
        const auto press = command(seq, true);
        world.submit(id, Commands{{press}});
        world.submit(id, Commands{{press}});
        world.step();
    }
    auto snapshot = wire(world.snapshot(id));
    const auto& winding = snapshot.players.at(0);
    require(winding.kick.active() && winding.kick.right && !winding.melee.enabled && winding.shots == 1 &&
            winding.weaponCoolingDown && player.controller.exertion().stamina < stamina && !scene.zombies.damage().injury(0),
            "Kick windup must replicate before the hit and charge once");
    require(winding.kick.height == 0 && winding.kick.yawDegrees == -90 && winding.pitch == -80 && winding.yaw == -45,
            "Changing view redirected the accepted kick");
    auto invalid = snapshot;
    invalid.players[0].kick.height = -1.01f;
    rejects([&] { wire(invalid); }, "Invalid kick height accepted");
    invalid.players[0].kick = winding.kick;
    invalid.players[0].kick.yawDegrees = 190;
    rejects([&] { wire(invalid); }, "Invalid kick heading accepted");
    snapshot.players[0].kick.elapsed = viewer::kickDurationSeconds;
    rejects([&] { wire(snapshot); }, "Expired kick pose accepted");
    for (std::uint64_t seq = 9; seq <= 80; ++seq) {
        world.submit(id, Commands{{command(seq, true)}});
        world.step();
    }
    const auto after = wire(world.snapshot(id)).players.at(0);
    const auto* injury = scene.zombies.damage().injury(0);
    const auto& target = scene.zombies.instances[0];
    require(!after.kick.active() && after.shots == 1 && after.combatFeedback.meleeHits == 1 &&
            injury && std::abs(injury->health - .86f) < .001f && !scene.zombies.damage().injury(1) &&
            !target.hasPhysicalPose() && target.restRoot[3].z < -2,
            "Held multiplayer kick must push, injure and release only one target");
    std::uint64_t sequence = 80;
    for (const float pitch : {0.f, -80.f, -15.f}) {
        world.submit(id, Commands{{command(++sequence, false)}});
        world.step();
        auto press = command(++sequence, true);
        press.pitch = pitch;
        world.submit(id, Commands{{press}});
        world.step();
        const auto kick = wire(world.snapshot(id)).players.at(0).kick.advanced(.1);
        require(kick.active() && kick.yawDegrees == -45 && kick.height == (pitch == 0 ? 1.f : pitch == -80 ? -1.f : .5f),
                "Local playback or the wire lost the snap, stomp or intermediate aim");
        for (int tick = 0; tick < 65; ++tick) world.step();
    }
}
void rejectedPunches(const Options& options) {
    Scene scene(options); openScene(scene);
    scene.zombies.instances.clear(); scene.zombies.rebuildSpatialIndex();
    World world(scene); const auto id=world.join(); world.submit(id,Commands{{fists(1)}});
    for(int n=0;n<600 && world.players().at(id).weapons.slot()!=viewer::punchSlot;++n) world.step();
    const auto& player=world.players().at(id);
    require(player.body.enabled() && player.body.canPunch(),"Rejection fixture did not enable fists");
    // Put both real arms in flight without advancing the equipment timer. The
    // test owns this non-const world; its inspection API only exposes const players.
    auto& body=const_cast<viewer::PlayerBody&>(player.body);
    require(body.punch({0,0,-1}) && body.punch({0,0,-1}) && !body.canPunch(),
            "Rejection fixture must make the alternating hand unavailable");
    const auto readyAt=player.weapons.equipped().readyAt;
    auto reload=fists(3,true); reload.reload=true;
    world.submit(id,Commands{{fists(2,true),reload,fists(4,true),fists(5,true)}});
    world.step();
    require(player.resolved==3 && player.shots==0 && player.weapons.equipped().readyAt==readyAt,
            "Rejected physical punches followed by a batched reload must not count or spend cooldown");

    body.follow(player.camera.position(),player.camera.direction(),false);
    body.follow(player.camera.position(),player.camera.direction(),true);
    require(body.canPunch(),"Rejection fixture must restore an available hand");
    world.step(); world.step();
    require(player.shots==0 && player.weapons.equipped().readyAt==readyAt,
            "Holding after physical rejection must not queue a punch");
    world.submit(id,Commands{{fists(6)}}); world.step();
    world.submit(id,Commands{{fists(7,true)}}); world.step();
    require(player.shots==1 && player.weapons.equipped().readyAt>readyAt &&
            (player.body.pose().striking|player.body.pose().returning)!=0,
            "A fresh click after physical rejection must start and count one real punch immediately");
}
void movingTargetContactsMatchSnapshot(const Options& options) {
    Scene scene(options); openScene(scene); scene.zombies.instances.resize(1); scene.zombies.rebuildSpatialIndex();
    World world(scene); const auto id=world.join(); world.submit(id,Commands{{fists(1)}});
    for(int n=0;n<600 && world.players().at(id).weapons.slot()!=viewer::punchSlot;++n) world.step();
    require(world.players().at(id).body.enabled(),"Moving-target fixture did not enable fists");
    auto& zombie=scene.zombies.instances[0];
    zombie.restRoot=zombie.restTransform=zombie.transform=glm::translate(glm::mat4(1),{0,0,-2.5f});
    scene.zombies.rebuildSpatialIndex(); scene.zombies.setPerceptionEnabled(true);
    auto filter=b3DefaultQueryFilter();
    filter.categoryBits=viewer::playerBodyCategory; filter.maskBits=viewer::meleeZombieCategory;
    int published=0;
    for(int tick=0;tick<5;++tick) {
        const float previous=zombie.restRoot[3].z;
        world.step();
        require(zombie.restRoot[3].z>previous+.02f && !zombie.ragdoll,
                "Moving-target fixture must keep approaching throughout the contact checks");
        const auto snapshot=wire(test_replication::readySnapshot(world,id));
        if (!snapshot.zombies.empty()) {
            ++published;
            require(snapshot.zombies.size()==1 &&
                    glm::distance(glm::vec3(snapshot.zombies[0].root[3]),glm::vec3(zombie.restRoot[3]))<.00051f,
                    "Moving target snapshot exceeded millimetre position quantization");
        }
        const auto ray=b3World_CastRayClosest(scene.physics->id(),{0,1,0},{0,0,-3},filter);
        require(ray.hit && std::abs(ray.point.z-(zombie.restRoot[3].z+.16f))<.0001f,
                "Melee contact surfaces must retain the full-precision moving pose between network updates");
    }
    require(published>=2,"Moving target did not publish recurring 20 Hz samples");
}
viewer::PlayerBodyPose runningPunchPose(const Options& options,bool batched,bool directStart) {
    Scene scene(options); openScene(scene); scene.zombies.instances.clear(); scene.zombies.rebuildSpatialIndex();
    World world(scene); const auto id=world.join(); world.submit(id,Commands{{fists(1)}});
    for(int n=0;n<600 && world.players().at(id).weapons.slot()!=viewer::punchSlot;++n) world.step();
    const auto& player=world.players().at(id);
    require(player.body.canPunch(),"Running aim fixture did not enable an available hand");
    // Begin with a running approach; a single input from rest now accelerates
    // gradually and cannot exercise aim during substantial tick displacement.
    auto movement=player.controller.movementState();
    movement.horizontalVelocity={player.controller.config().runSpeed,0};
    const_cast<viewer::FPSController&>(player.controller).restoreMovement(movement);
    const auto startEye=player.camera.position();
    if(directStart) {
        viewer::MeleeCombat melee(scene.physics);
        auto& body=const_cast<viewer::PlayerBody&>(player.body);
        require(melee.punch(body,startEye,player.camera.direction(),*scene.collision),
                "Running aim reference must launch from the current solved eye before movement");
    }
    auto first=fists(2,!batched && !directStart); first.movement.right=1; first.movement.run=true;
    if(batched) {
        auto second=first; second.sequence=3; second.left=!directStart;
        auto third=first; third.sequence=4;
        auto fourth=first; fourth.sequence=5;
        world.submit(id,Commands{{first,second,third,fourth}});
    } else world.submit(id,Commands{{first}});
    world.step();
    require(player.camera.position().x>startEye.x+.09f && player.resolved==(batched?3u:2u),
            "Running aim fixture must move one full tick and consume the intended punch command");
    require(player.shots==(directStart?0u:1u),"A running command must accept exactly one punch");
    return player.body.pose();
}
void runningPunchStartsAtSolvedEye(const Options& options) {
    for(const bool batched : {false,true}) {
        const auto reference=runningPunchPose(options,batched,true);
        const auto commanded=runningPunchPose(options,batched,false);
        require(commanded.striking==reference.striking && commanded.returning==reference.returning,
                "Commanded running punches must share the direct start-of-step strike state");
        for(std::size_t p=0;p<commanded.parts.size();++p)
            for(int c=0;c<4;++c)
                require(glm::distance(commanded.parts[p][c],reference.parts[p][c])<.00001f,
                        "Running punch aim must use the solved eye even after an earlier batched movement command");
    }
}
void simultaneousSharedImpact(const Options& options) {
    Scene scene(options); openScene(scene); scene.zombies.instances.resize(1); scene.zombies.rebuildSpatialIndex();
    scene.zombies.attachPhysics(scene.physics);
    viewer::PlayerBody first(scene.physics,1.7f),second(scene.physics,1.7f);
    first.follow({0,1.7f,0},{0,0,-1},true); second.follow({0,1.7f,0},{0,0,-1},true);
    first.punch({0,0,-1}); second.punch({0,0,-1});
    viewer::MeleePlayer bodies[]={{first,1},{second,2}}; viewer::MeleeCombat melee(scene.physics);
    melee.prepare(bodies,2,&scene.zombies,0);
    require(melee.contactStats().deformingMeshes==2,"Two players duplicated one zombie's two-sided contact surface");
    for(int n=0;n<30 && !scene.zombies.instances[0].staggered();++n)
        scene.physics->step(tickSeconds,[&](float step) {
            first.beforeStep(step); second.beforeStep(step); melee.prepare(bodies,2,&scene.zombies,0);
        },[&](float) {
            melee.finish(bodies,2,&scene.zombies,0); first.afterStep(); second.afterStep();
        });
    require(scene.zombies.ragdollCount()==0 && scene.zombies.instances[0].staggered() &&
            scene.zombies.instances[0].attackRevision==1 && first.returning(viewer::PlayerBodyPart::rightFist) &&
            second.returning(viewer::PlayerBodyPart::rightFist),
            "The first hit invalidated another player's solved contact before handoff");
}
void seatedFists(const Options& options) {
    Scene scene(options); openScene(scene);
    auto enter=vehicle_fixture::approach(scene,1);
    World world(scene); const auto id=world.join(); world.submit(id,Commands{{fists(1)}});
    for(int n=0;n<600 && world.players().at(id).weapons.slot()!=viewer::punchSlot;++n) world.step();
    require(wire(world.snapshot(id)).players[0].melee.enabled,"Seat fixture did not enable fists");
    enter.slot=viewer::punchSlot;
    enter.sequence=1;
    for (int i=0;i<16;++i) {
        ++enter.sequence;
        world.submit(id,Commands{{enter}}); world.step();
    }
    require(world.snapshot(id).players[0].vehicleClimb.has_value(),"Fist fixture missed the doorway");
    // Press punch during entry and keep it held after sitting down.
    for(int i=0;i<80;++i) {
        world.submit(id,Commands{{fists(++enter.sequence,true)}}); world.step();
    }
    const auto state=wire(world.snapshot(id)).players[0];
    require(state.vehicle==0 && state.seat==1 && !state.melee.enabled && state.shots==0 && !scene.vehicles->simulating(0),
            "A seated passenger punched, rendered hands, or activated parked physics");
}
void swordAuthority(const Options& options) {
    Scene scene(options); openScene(scene); World world(scene);
    const auto id = world.join();
    auto command = fists(1); command.slot = static_cast<std::uint8_t>(viewer::swordSlot);
    world.submit(id, Commands{{command}});
    for (int tick = 0; tick < 600 && world.players().at(id).weapons.slot() != viewer::swordSlot; ++tick) world.step();
    require(world.players().at(id).weapons.slot() == viewer::swordSlot, "Sword skill failed to equip on server");
    command.sequence = 2; command.left = true; command.drag = {-40, 0};
    world.submit(id, Commands{{command}}); world.submit(id, Commands{{command}}); world.step();
    const auto state = wire(world.snapshot(id)).players[0];
    require(state.slot == viewer::swordSlot && state.sword.direction == glm::vec2(-1, 0) && state.sword.elapsed >= 0,
            "Sword direction and animation did not survive snapshot round trip");
    auto invalid = world.snapshot(id); invalid.players[0].sword.direction = {0, 0};
    rejects([&] { encode(invalid); }, "Invalid sword direction was accepted");
    const auto freshCut = 3 + static_cast<std::uint64_t>(std::ceil(viewer::swordDurationSeconds / tickSeconds));
    for (std::uint64_t sequence = 3; sequence < freshCut; ++sequence) {
        command.sequence = sequence; command.drag = sequence < 20 ? glm::vec2(-40, 0) : glm::vec2(0);
        world.submit(id, Commands{{command}}); world.step();
    }
    require(world.players().at(id).shots == 1, "Recovery motion or a stationary held button repeated the cut");
    require(scene.zombies.damage().injury(0) != nullptr, "Authoritative sword cut missed the nearby zombie");
    std::uint64_t struck = 0;
    for (std::size_t actor=0; actor<scene.zombies.instances.size(); ++actor)
        if (scene.zombies.damage().injury(actor)) ++struck;
    require(wire(world.snapshot(id)).players[0].combatFeedback.meleeHits==struck,
            "Sword feedback must confirm each struck zombie once without replaying contacts during recovery");
    command.sequence = freshCut; command.drag = {30, 30};
    world.submit(id, Commands{{command}}); world.submit(id, Commands{{command}}); world.step();
    require(world.players().at(id).shots == 2, "A fresh held diagonal drag did not start exactly one second cut");
    const auto second = wire(world.snapshot(id)).players[0];
    require(second.sword.elapsed >= 0 && glm::distance(second.sword.direction, glm::normalize(glm::vec2(30, 30))) < 1e-6f,
            "The second held cut did not publish its new direction");
    command.sequence = freshCut + 1; command.cancelInteraction = true;
    world.submit(id, Commands{{command}}); world.step();
    require(wire(world.snapshot(id)).players[0].sword.elapsed == -1, "Cancelling interaction retained the sword attack");
    command.cancelInteraction = false;
    for (std::uint64_t sequence = freshCut + 2; sequence < freshCut + 40; ++sequence) {
        command.sequence = sequence; command.drag = {-40, 0};
        world.submit(id, Commands{{command}}); world.step();
    }
    require(world.players().at(id).shots == 2, "A cancelled hold restarted the sword without a physical release");
    command.sequence = freshCut + 40; command.left = false; command.drag = {};
    world.submit(id, Commands{{command}}); world.step();
    command.sequence = freshCut + 41; command.left = true; command.drag = {-30, 30};
    world.submit(id, Commands{{command}}); world.step();
    require(world.players().at(id).shots == 3, "A physical release did not rearm sword input after cancellation");
}
void axeAuthority(const Options& options) {
    Scene scene(options); openScene(scene);
    // Exercise one stopped contact; the broader arm arc can reach the side actor first.
    scene.zombies.instances.resize(1); scene.zombies.rebuildSpatialIndex();
    // Match this synthetic body's bounds. Its generic torso sphere extends
    // outside the mesh and can produce a deliberately rejected hit claim.
    scene.zombies.capsuleAssets.resize(1);
    viewer::ZombieBoneCapsule body;
    body.bone = -1; body.a = {0, .225f, 0}; body.b = {0, 1.575f, 0}; body.radius = .225f;
    scene.zombies.capsuleAssets[0].capsules.push_back(body);
    World world(scene);
    const auto id = world.join();
    auto command = fists(1); command.slot = static_cast<std::uint8_t>(viewer::axeSlot);
    world.submit(id, Commands{{command}});
    for (int tick = 0; tick < 600 && world.players().at(id).weapons.slot() != viewer::axeSlot; ++tick) world.step();
    require(world.players().at(id).weapons.slot() == viewer::axeSlot, "Axe skill failed to equip on server");
    command.sequence = 2; command.left = true; command.drag = {-40, 0};
    world.submit(id, Commands{{command}}); world.submit(id, Commands{{command}}); world.step();
    auto state = wire(world.snapshot(id)).players[0];
    require(state.slot == viewer::axeSlot && state.sword.direction == glm::vec2(-1, 0) && state.sword.elapsed >= 0,
            "Axe direction and animation did not survive snapshot round trip");
    bool stopped = false;
    const auto freshCut = 3 + static_cast<std::uint64_t>(std::ceil(viewer::swordDurationSeconds / tickSeconds));
    for (std::uint64_t sequence = 3; sequence < freshCut; ++sequence) {
        command.sequence = sequence; command.drag = {};
        world.submit(id, Commands{{command}}); world.step();
        state = wire(world.snapshot(id)).players[0];
        stopped |= state.sword.elapsed >= 0 && state.sword.stoppedElapsed >= viewer::swordWindupSeconds;
    }
    require(stopped && world.players().at(id).shots == 1, "Authoritative axe contact must stop exactly one held chop");
    require(scene.zombies.damage().injury(0) != nullptr, "Authoritative axe chop missed the nearby zombie");
    require(wire(world.snapshot(id)).players[0].combatFeedback.meleeHits==1,
            "A confirmed axe hit must publish one camera-feedback event");
    auto invalid = world.snapshot(id); invalid.players[0].sword.stoppedElapsed = .5f;
    rejects([&] { encode(invalid); }, "Invalid axe stop time was accepted");
    command.sequence = freshCut; command.drag = {30, 30};
    world.submit(id, Commands{{command}}); world.step();
    state = wire(world.snapshot(id)).players[0];
    require(state.shots == 2 && state.sword.stoppedElapsed == -1, "A fresh held chop must clear the old axe stop");
    command.sequence = freshCut + 1; command.cancelInteraction = true;
    world.submit(id, Commands{{command}}); world.step();
    require(wire(world.snapshot(id)).players[0].sword.elapsed == -1, "Cancellation must clear authoritative axe motion");
}
void knifeThrusts(const Options& options) {
    Scene scene(options); openScene(scene);
    scene.zombies.instances.clear(); scene.zombies.rebuildSpatialIndex();
    World world(scene); const auto id=world.join();
    for (int tick=0;tick<5;++tick) world.step();
    auto& player=const_cast<ServerPlayer&>(world.players().at(id));
    const auto knife=viewer::loadItem(resourceRoot()/"storage/items","hunting_knife");
    require(equipForMelee(player,knife.withCrafting(knife.inventory().model,
            {viewer::modelYMeleeGrip({0,-.06f,0})}).withId(101)),"Cannot equip knife");
    auto command=fists(1);
    command.slot=viewer::craftedSlot;
    command.right=true;
    const auto step=[&] {
        world.submit(id,Commands{{command}});
        world.step();
        ++command.sequence;
    };
    const float rested=player.controller.exertion().stamina;
    step();
    const float cost=rested-player.controller.exertion().stamina;
    require(player.shots==1 && cost>0,"Knife must stab and spend stamina on press");
    for (int i=0;i<60;++i) step();
    require(player.shots>=3 && player.shots<=5,"Knife must repeat only after each recovery");
    const float spent=rested-player.controller.exertion().stamina;
    require(spent>cost*(player.shots-1) && spent<=cost*player.shots+.0001f,
            "Each repeated thrust must spend once while stamina recovers between stabs");
    const auto count=player.shots;
    command.right=false;
    for (int i=0;i<60;++i) step();
    require(player.shots==count,"Knife continued after release");
    command.right=true;
    step();
    command.cancelInteraction=true;
    step();
    command.cancelInteraction=false;
    for (int i=0;i<60;++i) step();
    require(player.shots==count+1,"Cancelled knife attacks require a new press");
}
void thrustAuthority(const Options& options) {
    for (const auto slot : {viewer::swordSlot, viewer::axeSlot, viewer::craftedSlot}) {
        Scene scene(options); openScene(scene);
        scene.zombies.instances.clear(); scene.zombies.rebuildSpatialIndex();
        World world(scene); const auto id=world.join();
        for (int tick=0;tick<5;++tick) world.step();
        auto& player=const_cast<ServerPlayer&>(world.players().at(id));
        player.vitals.attributes().setUpperBodyMuscleMass(.5f);
        if (slot==viewer::craftedSlot) {
            const auto* reference=player.inventory.definition("reference_axe");
            require(reference && equipForMelee(player,reference->withCrafting(
                reference->inventory().model,{viewer::modelYMeleeGrip()}).withId(102)),
                "Thrust fixture must equip a gripped crafted item");
        } else require(player.weapons.equip(slot),"Thrust fixture must equip the native melee skill");
        auto command=fists(1); command.slot=static_cast<std::uint8_t>(slot); command.right=true;
        const float baseRate=viewer::meleeThrustPlaybackRate(player.weapons.meleeItem()->inventory().model.massKg);
        const float rate=baseRate*(slot==viewer::craftedSlot ? .8660254f : .7071068f);
        const float strongRate=baseRate*(slot==viewer::craftedSlot ? 1.2247449f : 1.4142136f);
        const float before=player.controller.exertion().stamina;
        world.submit(id,Commands{{command}}); world.submit(id,Commands{{command}}); world.step();
        auto state=wire(world.snapshot(id)).players[0];
        const auto cost=before-state.movement.exertion.stamina;
        require(slot==viewer::craftedSlot ? cost>.04f && cost<.055f : cost<=0,
                "Only the gripped thrust must spend stamina on an empty swing, once across retransmission");
        require(state.shots==1 && state.sword.attack==viewer::MeleeAttack::Thrust && state.sword.elapsed>=0 &&
                std::abs(state.sword.playbackRate-rate)<1e-6f,
                "A right press must start one authoritative thrust and publish its latched physical rate");
        auto invalid=world.snapshot(id);
        invalid.players[0].sword.attack=static_cast<viewer::MeleeAttack>(2);
        rejects([&]{encode(invalid);},"Invalid melee attack kind was accepted");
        invalid=world.snapshot(id); invalid.players[0].sword.playbackRate=0;
        rejects([&]{encode(invalid);},"A nonpositive melee playback rate was accepted");
        if (slot==viewer::swordSlot) {
            auto stopped=world.snapshot(id); stopped.players[0].sword.stoppedElapsed=.18f;
            require(wire(stopped).players[0].sword.stoppedElapsed==.18f,
                    "Sword thrust contact stops must survive the snapshot round trip");
        }
        player.vitals.attributes().setUpperBodyMuscleMass(2.f);
        command.sequence=2; command.right=false;
        world.submit(id,Commands{{command}}); world.step();
        command.sequence=3; command.right=true;
        world.submit(id,Commands{{command}}); world.step();
        state=wire(world.snapshot(id)).players[0];
        require(state.shots==1 && std::abs(state.sword.playbackRate-rate)<1e-6f,
                "A cooldown press must be discarded and active thrust speed must survive a strength change");
        const auto recovered=4+static_cast<std::uint64_t>(std::ceil(viewer::swordDurationSeconds/rate/tickSeconds));
        for (std::uint64_t sequence=4;sequence<recovered;++sequence) {
            command.sequence=sequence; world.submit(id,Commands{{command}}); world.step();
        }
        require(player.shots==1,"A held secondary button must not repeat or queue a cooldown thrust");
        command.sequence=recovered; command.cancelInteraction=true;
        world.submit(id,Commands{{command}}); world.step();
        command.sequence++; command.cancelInteraction=false;
        world.submit(id,Commands{{command}}); world.step();
        require(player.shots==1,"Cancelling a thrust must require a real secondary release");
        command.sequence++; command.right=false;
        world.submit(id,Commands{{command}}); world.step();
        command.sequence++; command.right=true;
        world.submit(id,Commands{{command}}); world.step();
        state=wire(world.snapshot(id)).players[0];
        require(state.shots==2 && state.sword.attack==viewer::MeleeAttack::Thrust &&
                std::abs(state.sword.playbackRate-strongRate)<1e-6f,
                "A fresh secondary press must thrust at the new authoritative strength");
        command.sequence++; command.objectHandling=true;
        world.submit(id,Commands{{command}}); world.step();
        command.sequence++; command.objectHandling=false;
        world.submit(id,Commands{{command}}); world.step();
        require(player.shots==2 && wire(world.snapshot(id)).players[0].sword.elapsed<0,
                "Holding secondary through temporary handling must not restart a cancelled thrust");
        command.sequence++; command.right=false;
        world.submit(id,Commands{{command}}); world.step();
        command.sequence++; command.right=true;
        world.submit(id,Commands{{command}}); world.step();
        require(player.shots==3,"A physical release after handling must rearm thrust input");
    }
}
void equipPhysicalAxe(ServerPlayer& player) {
    const auto* reference = player.inventory.definition("reference_axe");
    // Keep this gripped fixture distinct from the ungripped inventory prototype.
    require(reference && equipForMelee(player,
                reference->withCrafting(reference->inventory().model, {viewer::modelYMeleeGrip()}).withId(103)),
            "Velocity fixture must equip the physical reference axe");
}
void currentVelocityForCraftedContact(const Options& options) {
    const auto healthAfterCut = [&](float publishedVelocityX) {
        Scene scene(options); openScene(scene);
        scene.zombies.instances.resize(1);
        auto& zombie = scene.zombies.instances[0];
        // Fit both the axe's physical sweep and the nearby eye-to-feet query.
        zombie.restRoot = zombie.restTransform = zombie.transform =
            glm::translate(glm::mat4(1), {0, 0, -1.25f});
        scene.zombies.rebuildSpatialIndex();
        World world(scene); const auto id = world.join();
        for (int tick = 0; tick < 5; ++tick) world.step();
        // The world is mutable; its inspection API exposes players as const.
        auto& player = const_cast<ServerPlayer&>(world.players().at(id));
        require(player.started, "Velocity fixture must finish the input startup buffer");
        equipPhysicalAxe(player);
        const auto feet = player.controller.feet();
        for (std::uint64_t sequence = 1; sequence <= 50; ++sequence) {
            // Vary only last tick's published value. This stationary cut must
            // use the displacement solved for the current command instead.
            player.velocity = {publishedVelocityX, 0, 0};
            auto command = fists(sequence, true);
            command.slot = static_cast<std::uint8_t>(viewer::craftedSlot);
            command.drag = sequence == 1 ? glm::vec2(-40, 0) : glm::vec2(0);
            world.submit(id, Commands{{command}}); world.step();
        }
        require(glm::distance(player.controller.feet(), feet) < 1e-5f && player.shots == 1,
                "Velocity fixture must retain identical stationary movement and one physical swing");
        const auto* injury = scene.zombies.damage().injury(0);
        require(injury && injury->health < 1 && !zombie.ragdoll,
                "The stationary crafted cut must inflict a surviving physical injury");
        return injury->health;
    };
    const float toward = healthAfterCut(-3), away = healthAfterCut(3);
    require(std::abs(toward - away) < 1e-6f,
            "Crafted contact damage must use current solved velocity rather than stale published velocity");
}
void airborneCraftedContact(const Options& options) {
    const auto damage = [&](float riderSpeed, float targetSpeed) {
        Scene scene(options); openScene(scene);
        scene.zombies.instances.resize(1);
        scene.zombies.rebuildSpatialIndex();
        World world(scene);
        const auto id = world.join();
        for (int tick = 0; tick < 5; ++tick) world.step();
        auto& player = const_cast<ServerPlayer&>(world.players().at(id));
        equipPhysicalAxe(player);
        const auto car = scene.vehicles->add({0,viewer::vehiclePivotHeight,0});
        player.controller.teleport({0,2,.2f});
        player.controller.update(.5f,{},*scene.collision);
        require(player.controller.grounded(), "Server melee fixture missed the roof");
        auto cruising = player.controller.movementState();
        cruising.horizontalVelocity = cruising.vehicleCarry = {riderSpeed,0};
        player.controller.restoreMovement(cruising);
        scene.vehicles->setPose(car,scene.vehicles->pose(car),{riderSpeed,0,0});
        auto& zombie = scene.zombies.instances.front();
        for (std::uint64_t sequence = 1; sequence <= 40; ++sequence) {
            // Hold the contact geometry fixed for each run. Vary only the
            // two velocities seen by the server's physical damage calculation.
            const auto target = player.controller.feet() + glm::vec3(riderSpeed*tickSeconds,0,-1.25f);
            zombie.restRoot = zombie.restTransform = zombie.transform = glm::translate(glm::mat4(1),target);
            zombie.locomotionVelocity = {targetSpeed,0,0};
            scene.zombies.rebuildSpatialIndex();
            auto command = fists(sequence,true);
            command.slot = static_cast<std::uint8_t>(viewer::craftedSlot);
            command.movement.jump = sequence == 1;
            if (sequence == 1) command.drag = {-40,0};
            world.submit(id,Commands{{command}});
            world.step();
            require(!player.controller.grounded() && std::abs(player.velocity.x-riderSpeed) < .001f,
                    "The server lost the rider's velocity during an airborne swing");
            if (zombie.ragdoll) return 1.f;
            if (const auto* injury = scene.zombies.damage().injury(0)) return 1-injury->health;
        }
        throw std::runtime_error("Server missed the airborne axe contact");
    };
    const float still = damage(0,0), together = damage(-25,-25), closing = damage(-25,0);
    require(still > 0 && std::abs(together-still) < .001f && closing > still,
            "A fast airborne hit must gain damage only from motion relative to the target");
}
void authoritativeSwingMovement(const Options& options) {
    for (const float fraction : {.5f, 2.f}) {
        Scene scene(options); openScene(scene);
        scene.zombies.instances.clear(); scene.zombies.rebuildSpatialIndex();
        World world(scene); const auto id = world.join();
        for (int tick = 0; tick < 5; ++tick) world.step();
        auto& player = const_cast<ServerPlayer&>(world.players().at(id));
        viewer::ItemInventoryConfig definition;
        definition.name = "Swing movement fixture"; definition.type = "equipment";
        definition.width = definition.height = 1;
        viewer::ItemModelConfig model;
        // Vary the lever arm at a fixed, liftable weight. A unit cube about
        // the grip has inertia m * (1/6 + distance^2) in kg m^2.
        model.massKg = 12;
        viewer::ItemModelPart cube; cube.name = "load"; cube.material = "steel"; cube.size = {1, 1, 1};
        cube.center.x = std::sqrt(viewer::swingStopInertiaKgM2 * fraction / model.massKg - 1.f / 6);
        model.parts.push_back(cube);
        const auto item = viewer::Item("swing_movement_fixture", definition, {}, {}).withCrafting(model, {{}}).withId(104);
        player.vitals.attributes().setUpperBodyMuscleMass(2.f);
        require(equipForMelee(player,item), "The server fixture must equip the physical swing load");
        auto command = fists(1, true);
        command.slot = static_cast<std::uint8_t>(viewer::craftedSlot);
        command.drag = {40, 0}; command.movement.right = 1; command.movement.run = true;
        world.submit(id, Commands{{command}}); world.step();
        require(player.shots == 1, "The server movement fixture must start one real crafted swing");
        require(player.controller.exertion().stamina<.65f && player.controller.exertion().stamina>.5f,
                "The missed heavy swing must charge once against the strong character's smaller stamina pool");
        const auto rate = viewer::craftedSwingProperties(item).playbackRate * 1.2247449f;
        require(std::abs(wire(world.snapshot(id)).players.front().sword.playbackRate - rate) < 1e-6f,
                "The server must publish the strength-adjusted swing rate");
        player.vitals.attributes().setUpperBodyMuscleMass(.5f);
        auto movement = player.controller.movementState();
        movement.horizontalVelocity = {5.25f, 0}; player.controller.restoreMovement(movement);
        const float loadMultiplier = 1 - .005f * player.inventory.carriedMassKg();
        command.drag = {};
        for (std::uint64_t sequence = 2; sequence <= 31; ++sequence) {
            command.sequence = sequence;
            command.movement.swingMovementScale = 1; // An unrestricted client request cannot bypass the server load.
            world.submit(id, Commands{{command}}); world.step();
            const float expected = std::max(5.25f * loadMultiplier * std::max(0.f, 1 - fraction),
                5.25f - viewer::swingDecelerationMetresPerSecondSquared * loadMultiplier * (sequence - 1) * tickSeconds);
            require(std::abs(glm::length(player.controller.movementState().horizontalVelocity) - expected) < 2e-4f,
                    "The authoritative weapon must determine gradual swing braking and the maintained speed cap");
        }
        require(std::abs(wire(world.snapshot(id)).players.front().sword.playbackRate - rate) < 1e-6f,
                "The published swing rate must survive attribute changes during the attack");
        player.weapons.cancelTrigger();
        command.sequence = 32; command.left = false; command.movement.swingMovementScale = 0;
        const auto speed = glm::length(player.controller.movementState().horizontalVelocity);
        world.submit(id, Commands{{command}}); world.step();
        require(glm::length(player.controller.movementState().horizontalVelocity) > speed && player.shots == 1,
                "Ending the swing must restore acceleration and ignore a stale client movement restriction");
    }
}
void swordCorpseUpgrade(const Options& options) {
    Scene scene(options); openScene(scene);
    // Match the cut's raised-hand plane: the torso is encountered before the
    // far shoulder, so death must publish before that later severing contact.
    scene.zombies = sword_fixture::population(0, .2f);
    scene.zombies.setPerceptionEnabled(false); scene.zombies.attachPhysics(scene.physics);
    World world(scene); const auto id = world.join();
    auto command = fists(1); command.slot = static_cast<std::uint8_t>(viewer::swordSlot);
    world.submit(id, Commands{{command}});
    for (int tick = 0; tick < 600 && world.players().at(id).weapons.slot() != viewer::swordSlot; ++tick) world.step();
    require(world.players().at(id).weapons.slot() == viewer::swordSlot, "Sword upgrade fixture failed to equip");
    // The torso hit must be fatal before the later shoulder contact.
    for (int hit = 0; hit < 4; ++hit)
        require(scene.zombies.shoot({0, 1.5f, 0}, {0, 0, -1}, 1, viewer::ShotCaliber::high),
                "Sword upgrade fixture failed to injure torso");
    Scene replica(options); openScene(replica); replica.zombies = sword_fixture::population(0, .2f);
    Snapshots playback; test_replication::installSetups(playback, replica, scene);
    bool publishedIntact = false, publishedSevered = false;
    std::size_t handle = 0; std::uint64_t intactVersion = 0;
    for (std::uint64_t sequence = 2; sequence < 40; ++sequence) {
        command.sequence = sequence; command.left = true; command.drag = sequence == 2 ? glm::vec2(-40, 0) : glm::vec2(0);
        world.submit(id, Commands{{command}}); world.submit(id, Commands{{command}}); world.step();
        const double now = double(world.tick()) / 60;
        playback.push(wire(test_replication::readySnapshot(world, id)), now);
        while (const auto pose = world.nextPose(id)) {
            const auto bytes = encode(*pose);
            const auto copy = std::get<CorpsePose>(decode(bytes.data(), bytes.size()));
            playback.pushPose(replica, copy, now);
            world.poseSent(id, *pose); world.acknowledgePose(id, {pose->id, pose->version});
            if (pose->severedJoint < 0) {
                publishedIntact = true; handle = scene.zombies.instances[0].ragdollHandle; intactVersion = pose->version;
            } else {
                require(publishedIntact && pose->version > intactVersion && pose->severedJoint == 0 &&
                        scene.zombies.instances[0].ragdollHandle == handle,
                        "A sever after fatal damage must update the acknowledged corpse, without replacing its rig");
                publishedSevered = true;
            }
        }
        playback.apply(replica, now);
    }
    require(publishedIntact, "The fatal sword body hit did not publish an intact corpse");
    require(publishedSevered, "The later sword contact did not publish a severed corpse");
    require(replica.zombies.instances[0].severedJoint == 0, "The replica did not apply the later severed joint");
    require(world.players().at(id).shots == 1 && scene.zombies.ragdollCount() == 1,
            "Sword corpse upgrade repeated the attack or allocated another rig");
}

void combatStamina(const Options& options) {
    Scene scene(options); openScene(scene);
    scene.zombies.instances.clear(); scene.zombies.rebuildSpatialIndex();
    World world(scene);
    const auto id=world.join();
    world.submit(id,Commands{{fists(1)}});
    const auto& p=world.players().at(id);
    for (int n=0;n<600 && !p.body.enabled();++n) world.step();
    auto checkpoint=p.controller.movementState();
    checkpoint.exertion.stamina=0;
    const_cast<viewer::FPSController&>(p.controller).restoreMovement(checkpoint);
    PunchPrediction local;
    const auto tired=wire(world.snapshot(id)).players.front();
    local.reconcile(tired,world.tick(),0);
    local.advance(fists(2,true),.01,tired.melee.eye,*scene.collision);
    require(local.sample(.05,tired.melee.eye).striking,"Empty stamina blocked punch prediction");
    const auto ready=p.weapons.equipped().readyAt;
    for (int i=2;i<=20;++i) {
        world.submit(id,Commands{{fists(i,true)}}); world.step();
    }
    require(p.shots==1 && p.weapons.equipped().readyAt>ready && p.controller.exertion().strain>0,
            "An exhausted punch must still start cooldown and add strain");
    world.submit(id,Commands{{fists(21)}}); world.step();
    const float before=p.controller.exertion().strain;
    const auto straight=fists(22,true);
    world.submit(id,Commands{{straight}}); world.submit(id,Commands{{straight}});
    world.step();
    require(p.shots==1 && p.controller.exertion().strain<=before,
            "A repeated click during cooldown must not add strain");
    for (int i=23;i<=35;++i) { world.submit(id,Commands{{fists(i)}}); world.step(); }
    const auto state=wire(world.snapshot(id));
    require(state.players.front().melee.outcome==viewer::PunchOutcome::miss &&
            state.players.front().combatFeedback.meleeHits==0 &&
            std::count_if(state.sounds.begin(),state.sounds.end(),[](const auto& event) {
                return event.kind==SoundKind::punchAir;
            })==1, "A miss must produce one sweep and no hit feedback");
    checkpoint=p.controller.movementState(); checkpoint.exertion={};
    const_cast<viewer::FPSController&>(p.controller).restoreMovement(checkpoint);
    for (int i=36;i<=115;++i) {
        auto c=fists(i,i>=90);
        c.guard=i<=102; c.right=i>=90; c.drag={20,0};
        world.submit(id,Commands{{c}}); world.step();
        if (i==100) require(p.body.pose().guard>.99f && p.controller.exertion().stamina==1,
                            "Holding guard without taking a hit must be free");
    }
    require(p.shots==1 && p.body.pose().guard==0,"A press during guard fired on release");
}

void punchStrength(const Options& options) {
    Scene scene(options); openScene(scene);
    scene.zombies.instances.clear(); scene.zombies.rebuildSpatialIndex();
    World world(scene);
    const auto id = world.join();
    auto& player = const_cast<ServerPlayer&>(world.players().at(id));
    player.vitals.attributes().setUpperBodyMuscleMass(2.f);
    world.submit(id, Commands{{fists(1)}});
    for (int n = 0; n < 600 && !player.body.enabled(); ++n) world.step();
    const auto state = wire(world.snapshot(id)).players.front();
    const auto tick = world.tick();
    const auto eye = state.melee.eye;
    const auto right = [](const viewer::PlayerBodyPose& pose) {
        return glm::vec3(pose.parts[std::size_t(viewer::PlayerBodyPart::rightFist)][3]);
    };
    const auto preview = [&](const PlayerState& snapshot) {
        PunchPrediction local;
        local.reconcile(snapshot, tick, 0);
        local.advance(fists(2, true), 0, eye, *scene.collision);
        return right(local.sample(4./60, eye));
    };
    auto lighter = state;
    lighter.attributes.setUpperBodyMuscleMass(.5f);
    const auto strong = preview(state);
    require(glm::distance(strong, preview(lighter)) > .01f,
            "The local punch preview must use the replicated muscle mass");
    world.submit(id, Commands{{fists(2, true)}});
    for (int n = 0; n < 4; ++n) world.step();
    require(player.body.pose().striking == 2 && glm::distance(strong, right(player.body.pose())) < .005f,
            "The server and local preview must agree during a strong punch");
}

void injuredFists(const Options& options) {
    using viewer::InjuryBodyPart;
    using viewer::InjuryType;
    Scene scene(options); openScene(scene);
    scene.dayNight.dayLengthSeconds = 0;
    scene.zombies.instances.clear(); scene.zombies.rebuildSpatialIndex();
    World world(scene);
    const auto id = world.join(), observer = world.join();
    auto& player = const_cast<ServerPlayer&>(world.players().at(id));
    world.submit(id, Commands{{fists(1)}});
    for (int n = 0; n < 600 && !player.body.enabled(); ++n) world.step();
    auto& health = player.vitals.healthState();
    health.addInjury({InjuryBodyPart::RightHand, InjuryType::Bruise, .05f, 1});
    health.addInjury({InjuryBodyPart::RightShoulder, InjuryType::Bruise, .05f, 0, 1});
    const auto injured = wire(world.snapshot(id)).players.front();
    const auto tick = world.tick();
    const auto peer = wire(world.snapshot(observer)).players.front();
    require(injured.medical && injured.medical->injuries().size() == 2 && !peer.medical &&
            peer.melee.armInjury == glm::vec2(0, 1) && peer.melee.armInjury == injured.melee.armInjury,
            "Arm prediction must use the owner's private wounds");
    const auto eye = injured.melee.eye;
    const auto right = [](const viewer::PlayerBodyPose& pose) {
        return glm::vec3(pose.parts[std::size_t(viewer::PlayerBodyPart::rightFist)][3]);
    };
    // Simulate a delayed reply through the longest weak hook. Falling back
    // to the old idle pose here would retract the hand before contact.
    PunchPrediction delayed;
    delayed.reconcile(injured, tick, 0);
    auto slowHook = fists(2); slowHook.right = true; slowHook.drag = {-20, 0};
    delayed.advance(slowHook, 0, eye, *scene.collision);
    require(glm::distance(right(delayed.sample(.30, eye)), right(injured.melee)) > .45f &&
            glm::distance(right(delayed.sample(.41, eye)), right(injured.melee)) < .00001f,
            "Delayed hook must extend fully, then expire without inventing a server hit");
    PunchPrediction local;
    local.reconcile(injured, tick, 0);
    const auto send = [&](const Command& command, double now) {
        local.advance(command, now, eye, *scene.collision);
        world.submit(id, Commands{{command}});
        world.step();
    };
    send(fists(2, true), 0);
    send(fists(3), 1./60);
    for (int n = 2; n < 13; ++n) world.step();
    const auto preview = local.sample(13./60, eye);
    const auto solved = wire(world.snapshot(id)).players.front();
    require(solved.melee.striking == 2 && preview.striking == 2 && preview.armInjury == injured.melee.armInjury &&
            glm::distance(right(solved.melee), right(preview)) < .005f,
            "Weak hand preview must follow the server past the normal extension timeout");
    local.reconcile(solved, world.tick(), 13./60);
    for (int n = 13; n < 50; ++n) world.step();
    const auto recovering = wire(world.snapshot(id)).players.front();
    require(recovering.melee.ready == 1 && recovering.melee.returning == 2 && !recovering.weaponCoolingDown,
            "Global cooldown must expire while only the injured arm is recovering");
    local.reconcile(recovering, world.tick(), 50./60);
    auto hook = fists(4); hook.right = true; hook.drag = {-20, 0};
    send(hook, 51./60);
    require(!local.sample(52./60, eye).striking && player.shots == 1 && !player.body.pose().nextRight,
            "Busy right hook must be rejected without spending the next left");
    send(fists(5, true), 52./60);
    require(local.sample(53./60, eye).striking == 1 && player.body.pose().striking == 1 && player.shots == 2,
            "Healthy left must remain usable during the right arm's long recovery");
    send(fists(6), 53./60);
    health.advance(1200, {12, 1200}, true);
    for (int n = 0; n < 150; ++n) world.step();
    const auto healed = wire(world.snapshot(id)).players.front();
    require(healed.medical && healed.medical->injuries().empty() && healed.melee.ready == 3 && healed.melee.nextRight &&
            wire(world.snapshot(observer)).players.front().melee.armInjury == glm::vec2(0),
            "Healing must restore the injured hand without changing hand order");
    local.reconcile(healed, world.tick(), 4);
    local.reconcile(injured, tick, 4.01);
    // Compare with a fresh preview at the same tick. The live torso can
    // retain some motion from the previous punch even at rest.
    PunchPrediction fresh;
    fresh.reconcile(healed, world.tick(), 4);
    fresh.advance(fists(7, true), 4.1, eye, *scene.collision);
    send(fists(7, true), 4.1);
    require(glm::distance(right(local.sample(4.2, eye)), right(fresh.sample(4.2, eye))) < .00001f,
            "A stale medical snapshot weakened the healed hand");
    for (int n = 1; n < 13; ++n) world.step();
    require(player.shots == 3 && player.body.pose().returning == 2 && local.sample(4.1 + 13./60, eye).returning == 2,
            "The healed right hand must finish its extension on both client and server");
}

void directionalFists(const Options& options) {
    using viewer::PunchStyle;
    Scene scene(options); openScene(scene);
    scene.zombies.instances.clear(); scene.zombies.rebuildSpatialIndex();
    World world(scene);
    const auto id = world.join();
    const auto observer = world.join();
    world.submit(id, Commands{{fists(1)}});
    for (int n=0; n<600 && !world.players().at(id).body.enabled(); ++n) world.step();
    const auto guard = wire(world.snapshot(id)).players.front();
    require(guard.melee.enabled && guard.melee.ready == 3, "Missing hand readiness on join");
    const auto arm = std::size_t(viewer::PlayerBodyPart::leftFist);
    const auto eye = guard.melee.eye;
    const auto position = [arm](const auto& pose) { return glm::vec3(pose.parts[arm][3]); };
    const auto drag = [](std::uint64_t seq, glm::vec2 pixels) {
        auto c = fists(seq); c.right = true; c.drag = pixels;
        const auto bytes = encode(Commands{{c}});
        return std::get<Commands>(decode(bytes.data(),bytes.size())).commands.front();
    };
    PunchPrediction preview;
    preview.reconcile(guard, world.tick(), 0);
    auto first = drag(2,{7,0}), second = drag(3,{5,0});
    preview.advance(first, .01, eye, *scene.collision);
    preview.advance(second, .03, eye, *scene.collision);
    const auto predicted = preview.sample(.10, eye);
    require(predicted.striking == 1 && predicted.styles[0] == PunchStyle::leftHook &&
            position(predicted).x < position(guard.melee).x - .06f &&
            world.players().at(id).shots == 0, "Local hook waited for authority or touched the scene");
    const auto shifted = preview.sample(.10, eye + glm::vec3(2,0,1));
    require(glm::distance(position(shifted), position(predicted)+glm::vec3(2,0,1)) < .0001f,
            "Predicted hand did not follow the local eye");

    // Both clients use the same confirmation, even when the triggering pair
    // is retransmitted and an older command was already consumed.
    world.submit(id, Commands{{first,second}});
    world.step();
    require(world.players().at(id).shots == 0,"Insufficient travel accepted");
    world.submit(id, Commands{{first,second}});
    world.step();
    const auto ack = wire(world.snapshot(id)).players.front();
    const auto peer = wire(world.snapshot(observer)).players.front();
    require(std::abs(guard.movement.exertion.stamina - ack.movement.exertion.stamina - .045f) < .0002f,
            "A retransmitted hook spent the wrong amount of stamina");
    require(ack.shots == 1 && ack.punchSequence == 3 && ack.punchTick == world.tick() &&
            ack.melee.styles[0] == PunchStyle::leftHook && ack.melee.striking == 1 &&
            ack.melee.nextRight && peer.punchSequence == 3 && peer.melee.styles == ack.melee.styles,
            "Observer lost authoritative hook hand, style or trigger");
    preview.reconcile(ack, world.tick(), .10);
    require(glm::distance(position(predicted), position(preview.sample(.10, eye))) < .0001f,
            "Delayed acceptance rewound the predicted hook");
    auto contact = ack;
    contact.melee.striking = 0; contact.melee.returning = 1;
    preview.reconcile(contact, world.tick()+1, .11);
    preview.reconcile(ack, world.tick(), .12);
    const auto stopped = preview.sample(.15, ack.melee.eye);
    require(stopped.returning == 1 && glm::distance(position(stopped), position(contact.melee)) < .0001f,
            "Early contact or stale packets continued a predicted punch");
    for (std::uint64_t seq=4; seq<=70; ++seq) {
        world.submit(id, Commands{{drag(seq,{0,20})}}); world.step();
    }
    require(world.players().at(id).shots==1,"Held right button repeated after cooldown");
    world.submit(id, Commands{{fists(71),drag(72,{0,-15}),drag(73,{0,30}),fists(74)}});
    for (int n=0; n<5 && world.players().at(id).resolved<74; ++n) world.step();
    require(world.players().at(id).shots==1,"Cancelled gesture survived a command burst");
    world.submit(id, Commands{{drag(75,{0,15})}}); world.step();
    const auto rising = wire(world.snapshot(id)).players.front();
    require(rising.shots==2 && rising.punchSequence==75 && rising.melee.styles[1]==PunchStyle::rising &&
            rising.melee.striking==2 && !rising.melee.nextRight, "Rising input lost the next alternating hand");

    // Interrupt a partial gesture with a vault. Holding the button beyond
    // touchdown must not arm a new gesture on either side of the connection.
    for (std::uint64_t seq=76; seq<=145; ++seq) {
        world.submit(id, Commands{{fists(seq)}}); world.step();
    }
    const auto& player = world.players().at(id);
    auto& controller = const_cast<viewer::FPSController&>(player.controller);
    world.submit(id, Commands{{drag(146,{6,0})}}); world.step();
    const auto ground = controller.movementState();
    auto airborne = ground;
    airborne.grounded = false;
    airborne.vault = viewer::PlayerVault{ground.feet, ground.feet+glm::vec3(0,.8f,-.6f),
                                         ground.feet+glm::vec3(0,0,-1.54f), .33f};
    controller.restoreMovement(airborne);
    world.submit(id, Commands{{drag(147,{1,0})}}); world.step();
    require(!player.body.enabled(), "Vault kept the punching body active");
    controller.restoreMovement(ground);
    world.submit(id, Commands{{drag(148,{18,0})}}); world.step();
    require(player.body.enabled() && player.shots==2, "Interrupted hook fired after landing");
    world.submit(id, Commands{{fists(149)}}); world.step();
    world.submit(id, Commands{{drag(150,{-18,0})}}); world.step();
    require(player.shots==3 && player.body.pose().styles[1]==PunchStyle::rightHook,
            "Fresh right hook after landing was lost");

    PunchPrediction rejected;
    rejected.reconcile(guard,1,1);
    rejected.advance(fists(2,true),1.01,eye,*scene.collision);
    require(rejected.sample(1.07,eye).striking==2,"A normal click did not predict immediately");
    auto no = guard; no.resolved=2;
    rejected.reconcile(no,2,1.08);
    require(!rejected.sample(1.14,eye).striking,"Rejected motion retained an active hand");
    rejected.advance(fists(3,true),1.15,eye,*scene.collision);
    require(!rejected.sample(1.16,eye).striking,"Rejection retried without a fresh press");
    rejected.advance(fists(4),1.17,eye,*scene.collision);
    rejected.advance(fists(5,true),1.18,eye,*scene.collision);
    require(rejected.sample(1.20,eye).striking==2,"Rejected local punch consumed cooldown");
    no.resolved=5; no.melee={}; no.slot=0;
    rejected.reconcile(no,3,1.21);
    require(!rejected.sample(1.22,eye).enabled,"Unequip retained prediction");
    auto back = guard; back.resolved=5;
    rejected.reconcile(back,4,1.23);
    rejected.advance(fists(6,true),1.24,eye,*scene.collision);
    require(!rejected.sample(1.27,eye).striking,"Re-equipping predicted a held click twice");
}

void interpolation(const Options& options) {
    Scene scene(options);
    auto physics=std::make_shared<viewer::PhysicsWorld>(); viewer::PlayerBody body(physics,1.7f);
    body.follow({0,1.7f,0},{0,0,-1},true);
    PlayerState p; p.id=1; p.slot=static_cast<std::uint8_t>(viewer::punchSlot); p.melee=body.pose();
    Snapshot a; a.tick=10; a.players.push_back(p);
    auto b=a; b.tick=22; b.players[0].movement.feet.x=1; b.players[0].melee.eye.x=1;
    b.players[0].melee.armInjury = {1, .6f};
    b.players[0].melee.guardBreak = .8f;
    for (auto& part : b.players[0].melee.parts) {
        part[3].x+=1;
        const auto rotation=glm::rotate(glm::mat4(1),glm::radians(90.f),glm::vec3(0,1,0));
        for (int c=0;c<3;++c) part[c]=rotation*part[c];
    }
    Snapshots playback; playback.push(wire(a),0); playback.push(wire(b),.2); playback.apply(scene,.2);
    const auto& pose=playback.players()[0].melee;
    require(std::abs(pose.eye.x-.5f)<.001f && viewer::validPlayerBodyPose(pose),
            "Player body did not interpolate with rigid dimensions and movement");
    require(glm::distance(pose.armInjury, glm::vec2(.5f, .3f)) < .001f && std::abs(pose.guardBreak - .4f) < .001f,
            "Arm lowering and guard break did not follow buffered playback");
    require(!playback.push(a,.3),"Reordered snapshots replaced a newer physical pose");
    auto unequipped=b; unequipped.tick=34; unequipped.players[0].slot=0; unequipped.players[0].melee={};
    playback.push(wire(unequipped),.4); playback.apply(scene,.4);
    require(!playback.players()[0].melee.enabled,"Unequipping replayed an older punch pose");
}
}
int main(int argc,char** argv) {
    try {
        require(argc==2,"Expected test map");
        Options options; options.map=argv[1]; options.zombieCount=0; options.trees=options.forests=false;
        poseProtocol(); swordAuthority(options); axeAuthority(options); knifeThrusts(options); thrustAuthority(options); currentVelocityForCraftedContact(options); authoritativeSwingMovement(options); swordCorpseUpgrade(options); authoritativeHits(options); rejectedPunches(options); movingTargetContactsMatchSnapshot(options);
        airborneCraftedContact(options);
        runningPunchStartsAtSolvedEye(options); simultaneousSharedImpact(options); seatedFists(options); interpolation(options);
        authoritativeKick(options);
        directionalFists(options);
        combatStamina(options);
        punchStrength(options);
        injuredFists(options);
        std::cout<<"Multiplayer melee authority, shared contacts, replication and cleanup passed\n";
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
