#include "outgoing_snapshots.hpp"
#include "fragments.hpp"
#include "server/replication.hpp"
#include "server/snapshot_schedule.hpp"
#include "server/world.hpp"
#include "client/snapshots.hpp"
#include "playback_floor.hpp"
#include "zombie_replication_fixture.hpp"
#include "../../tests/window_fixture.hpp"
#include "window_layer.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
using namespace multiplayer;
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void staggeredSnapshots() {
    using Schedule = SnapshotSchedule;
    const auto start = Schedule::Clock::time_point{};
    Schedule schedule(start);
    Schedule::Loads loads{};
    std::array<std::size_t, 4> phase{};
    for (auto& index : phase) {
        index = Schedule::leastLoaded(loads);
        ++loads[index];
    }
    require(loads == Schedule::Loads{2, 1, 1}, "Four players must share three send slots");
    std::array<unsigned, 4> sends{};
    for (int tick = 0; tick < 60; ++tick) {
        const auto now = start + tick * Schedule::slot;
        const auto due = schedule.poll(now, false);
        require(std::count(due.begin(), due.end(), true) == 1, "Normal slots must have one group due");
        for (std::size_t i = 0; i < phase.size(); ++i)
            if (due[phase[i]]) ++sends[i];
        require(schedule.poll(now + std::chrono::milliseconds(1), false) == Schedule::Due{},
                "Polling between ticks repeated a snapshot");
    }
    require(sends == std::array<unsigned, 4>{20, 20, 20, 20}, "Staggering changed a player's send rate");
    --loads[phase[1]];
    require(Schedule::leastLoaded(loads) == phase[1], "A new peer should fill the vacated slot");
    const Schedule::Due everyone{true, true, true};
    const auto late = start + std::chrono::seconds(3);
    require(schedule.poll(late, false) == everyone && schedule.poll(late, false) == Schedule::Due{},
            "A stall must coalesce old sends into one current update per peer");
    require(schedule.poll(late, true) == everyone, "Starting sleep must notify all players immediately");
    for (int step = 1; step < 30; ++step)
        require(schedule.poll(late + step * Schedule::slot / 30, true) == Schedule::Due{},
                "Accelerated physics steps must not accelerate network sends");
    require(schedule.poll(late + Schedule::slot, false) == everyone, "Waking must notify all players immediately");
}
void pacedSnapshots() {
    OutgoingSnapshots outgoing;
    // A valid large snapshot at the protocol's maximum prop/door capacities.
    Snapshot snapshot; snapshot.tick = 1;
    snapshot.zombies.resize(maxZombieUpdatesPerSnapshot);
    for (std::size_t i = 0; i < snapshot.zombies.size(); ++i) snapshot.zombies[i].id = static_cast<std::uint32_t>(i);
    snapshot.doors.resize(maxDoors);
    for (std::size_t i = 0; i < snapshot.doors.size(); ++i) snapshot.doors[i].id = static_cast<std::uint32_t>(i);
    snapshot.boxes.resize(maxBoxes);
    for (std::size_t i = 0; i < snapshot.boxes.size(); ++i) snapshot.boxes[i].id = static_cast<std::uint32_t>(i);
    outgoing.enqueue(encode(snapshot));
    Fragments fragments;
    std::vector<std::uint64_t> delivered;
    std::size_t attempts = 0;
    const auto send = [&](const auto& bytes) {
        // Model recurring transport backpressure without any packet loss.
        if (++attempts % 7 == 0) return false;
        const auto part = std::get<Fragment>(decode(bytes.data(), bytes.size()));
        if (const auto complete = fragments.add(part))
            delivered.push_back(std::get<Snapshot>(decode(complete->data(), complete->size())).tick);
        return true;
    };
    for (int tick = 0; tick < 200; ++tick) {
        snapshot.tick = static_cast<std::uint64_t>(tick + 2);
        outgoing.enqueue(encode(snapshot));
        outgoing.pump(2000, send);
    }
    for (int tick = 0; tick < 1000 && !outgoing.empty(); ++tick) outgoing.pump(2000, send);
    require(outgoing.empty() && delivered.size() >= 3, "Backpressure produced only incomplete snapshot prefixes");
    require(delivered.front() == 1 && delivered.back() == 201, "Active/newest snapshot was lost");
    require(delivered.size() < 20, "Obsolete pending snapshots accumulated instead of coalescing");
}
void poseProtocol() {
    CorpsePose pose; pose.id = 7; pose.version = 123; pose.bones.resize(maxBones, glm::mat4(1));
    pose.severedJoint = 9; pose.tick = 120; pose.sleeping = true;
    const auto bytes = encode(pose);
    const auto copy = std::get<CorpsePose>(decode(bytes.data(), bytes.size()));
    require(copy.id == 7 && copy.version == 123 && copy.tick == 120 && copy.sleeping && copy.bones == pose.bones && copy.severedJoint == 9,
            "Independent pose wire encoding lost separation or skinning state");
    auto invalidJoint = bytes; invalidJoint.back() = 255;
    bool invalidRejected = false;
    try { decode(invalidJoint.data(), invalidJoint.size()); } catch (const std::runtime_error&) { invalidRejected = true; }
    require(invalidRejected, "Invalid severed joint was accepted from the wire");
    const auto ack = encode(PoseAck{7, 123});
    require(std::get<PoseAck>(decode(ack.data(), ack.size())).version == 123, "Pose acknowledgement lost its version");
    for (std::size_t size = 0; size < bytes.size(); size += 31) {
        bool rejected = false;
        try { decode(bytes.data(), size); } catch (const std::runtime_error&) { rejected = true; }
        require(rejected, "Truncated bulk pose accepted");
    }
    pose.bones.emplace_back(1);
    bool rejected = false;
    try { encode(pose); } catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "Bulk pose bypassed the skeleton budget");
}
enum class PhysicalPose { corpse, blast, vehicle, attack };
void poseCadence(Scene& scene, PhysicalPose kind) {
    scene.zombies = viewer::ZombieLayer{};
    scene.zombies.assets.emplace_back().skeleton.resize(1);
    auto& instance = scene.zombies.instances.emplace_back();
    const glm::vec3 feet(120, 6, -80);
    instance.restRoot = glm::translate(glm::mat4(1), feet);
    instance.transform = instance.restTransform = instance.restRoot * glm::translate(glm::mat4(1), {5, 1, -3});
    const bool attack = kind == PhysicalPose::attack;
    scene.zombies.setRagdollPalette(0, {glm::mat4(1)}, attack);
    instance.blastRagdoll = kind == PhysicalPose::blast;
    instance.vehicleImpactRagdoll = kind == PhysicalPose::vehicle;
    instance.attackClip = attack ? 1 : 0; instance.attackRevision = attack ? 1 : 0;
    // Cover both sides of the former twenty-metre threshold, including height.
    const std::array<glm::vec3, 4> observers{{feet, feet + glm::vec3(20, 0, 0),
        feet + glm::vec3(20.01f, 0, 0), feet + glm::vec3(0, 20.01f, 0)}};
    std::array<Replication, 4> peers;
    Snapshot state; state.tick = 120;
    const auto send = [&](Replication& peer) {
        const auto pose = peer.nextPose(scene);
        require(pose && pose->tick == state.tick && pose->version == instance.ragdollPoseVersion &&
                pose->activeAttackRevision == instance.attackRevision && pose->sleeping == instance.ragdollSleeping,
            "Uniform cadence lost the complete current physical pose");
        peer.sent(*pose); peer.acknowledge({pose->id, pose->version});
    };
    for (std::size_t i = 0; i < peers.size(); ++i) {
        test_replication::readySnapshot(peers[i], scene, observers[i], state);
        send(peers[i]);
    }
    for (std::uint64_t tick = 121; tick <= 180; ++tick) {
        state.tick = tick; ++instance.ragdollPoseVersion;
        for (std::size_t i = 0; i < peers.size(); ++i) {
            peers[i].snapshot(scene, observers[i], state);
            if (tick % 3 == 0) send(peers[i]);
            else require(!peers[i].nextPose(scene), "Physical pose exceeded twenty Hz");
        }
    }
    auto& peer = peers[0];
    state.tick += 3; peer.snapshot(scene, observers[0], state);
    require(!peer.nextPose(scene), "Unchanged poses must not be resent at twenty Hz");
    ++instance.ragdollPoseVersion;
    peer.snapshot(scene, observers[0], state);
    const auto pending = peer.nextPose(scene);
    require(pending.has_value(), "Changed pose was lost after an idle interval");
    peer.sent(*pending);
    ++instance.ragdollPoseVersion;
    state.tick += 3; peer.snapshot(scene, observers[0], state);
    require(!peer.nextPose(scene), "Twenty-Hz mode bypassed the in-flight acknowledgement");
    peer.acknowledge({pending->id, pending->version});
    send(peer);
    instance.ragdollSleeping = true;
    ++instance.ragdollPoseVersion;
    state.tick += 3; peer.snapshot(scene, observers[0], state); send(peer);
    state.tick += 3; peer.snapshot(scene, observers[0], state);
    require(!peer.nextPose(scene), "Settled unchanged poses must stop sending");
    scene.zombies = viewer::ZombieLayer{};
}
void corpseTransfers(Scene& scene) {
    constexpr std::size_t corpseCount = 140;
    scene.zombies.assets.emplace_back();
    scene.zombies.assets[0].skeleton.resize(maxBones);
    for (std::size_t i = 0; i < corpseCount; ++i) {
        viewer::ZombieInstance instance;
        instance.transform[3] = {static_cast<float>(i), 0, 0, 1};
        scene.zombies.instances.push_back(instance);
        scene.zombies.setRagdollPalette(i, std::vector<glm::mat4>(maxBones, glm::mat4(1)));
    }
    Replication replication;
    Snapshot base; base.tick = 1; base.players.push_back({}); base.players[0].id = 1;
    const auto essential = test_replication::readySnapshot(replication, scene, {0, 0, 0}, base);
    require(essential.zombies.size() == corpseCount && encode(essential).size() < 7000,
        "Bulk corpse palettes inflated essential state");
    std::vector<CorpsePose> active;
    for (std::size_t i = 0; i < Replication::maxPoseTransfers; ++i) {
        const auto pose = replication.nextPose(scene);
        require(pose && pose->id == i, "Bulk selection is not fair/deterministic");
        replication.sent(*pose); active.push_back(*pose);
    }
    require(active.size() == 100, "Peer must allow 100 distinct corpse transfers before acknowledgement");
    require(!replication.nextPose(scene), "Slow peer exceeded the in-flight pose bound");
    // Keep changing the first corpse while all transfers are blocked.
    for (int i = 0; i < 100; ++i) {
        ++scene.zombies.instances[0].ragdollPoseVersion;
        base.tick++;
        require(replication.snapshot(scene, {0, 0, 0}, base).tick == base.tick,
            "Bulk backpressure blocked essential snapshots");
        require(!replication.nextPose(scene), "Changing poses accumulated unbounded versions");
    }
    for (const auto& pose : active) replication.acknowledge({pose.id, pose.version});
    std::set<std::uint32_t> seen;
    for (std::size_t i = 0; i < corpseCount; ++i) {
        const auto pose = replication.nextPose(scene);
        require(pose.has_value(), "Unsent or changed corpse pose was lost");
        if (pose->id == 0) require(pose->version == scene.zombies.instances[0].ragdollPoseVersion,
            "Bulk transfer queued obsolete intermediate versions");
        replication.sent(*pose); replication.acknowledge({pose->id, pose->version}); seen.insert(pose->id);
        if (!replication.nextPose(scene)) break;
    }
    require(seen.size() == corpseCount - active.size() + 1 && seen.count(0),
        "Moving corpses starved other corpse transfers");
    Replication lateJoin;
    test_replication::readySnapshot(lateJoin, scene, {0, 0, 0}, base);
    require(lateJoin.nextPose(scene).has_value(), "Late join lost initial corpse poses");
    // Unknown/future acknowledgements must not release transfer slots.
    bool rejected = false;
    try { lateJoin.acknowledge({0, 1000}); } catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "Unsent pose acknowledgement accepted");
}
void retryWithPendingCorpse(const Options& options) {
    Scene host(options), client(options, {}, std::nullopt, SceneRole::Replica);
    for (auto* scene : {&host, &client}) {
        scene->zombies.assets.emplace_back().skeleton.resize(1);
        scene->zombies.dismembermentAssets.emplace_back().meshes.resize(1);
        scene->zombies.instances.emplace_back();
    }
    auto& source = host.zombies.instances[0];
    auto& actor = client.zombies.instances[0];
    actor.removed = true;
    const glm::vec3 feet{client.spawnEye.x, 10, client.spawnEye.z};
    const auto blocked = [&] {
        return !client.collision->contacts(feet, .3f, 1.8f, 0, 0, viewer::ContactPolicy::player).empty();
    };
    Replication peer;
    Snapshots playback;
    Snapshot base; base.tick = 60; base.missionAttempt = 1;
    const auto deliver = [&](double now) {
        const auto bytes = encode(peer.snapshot(host, feet, base));
        require(playback.push(std::get<Snapshot>(decode(bytes.data(), bytes.size())), now),
            "Fresh mission snapshot was rejected");
        playback.apply(client, now);
    };
    source.severedJoint = 0;
    host.zombies.setRagdollPalette(0, {glm::mat4(1)});
    peer.snapshot(host, feet, base);
    const auto setup = peer.nextSetups(host);
    require(setup && setup->zombies.size() == 1, "Missing initial appearance");
    peer.setupsSent(*setup);
    playback.pushSetups(client, *setup);
    peer.acknowledgeSetups(test_replication::acknowledge(*setup));
    deliver(0);
    const auto old = peer.nextPose(host);
    require(old && old->severedJoint == 0, "Missing original corpse transfer");
    peer.sent(*old);
    playback.pushPose(client, *old, .01); playback.apply(client, .01);
    require(actor.ragdoll && !actor.removed && actor.severedJoint == 0 && !blocked(),
        "Severed corpse was not displayed correctly before retry");

    // Keep the acknowledgement in flight while the server reuses the slot.
    peer.resetMission();
    host.zombies.removeRagdoll(0);
    host.zombies.respawnZombie(0, glm::translate(glm::mat4(1), feet));
    ++base.missionAttempt; base.tick += 3;
    deliver(.05);
    require(!peer.nextSetups(host) && !actor.removed && !actor.hasPhysicalPose() &&
            actor.severedJoint == -1 && blocked(), "Retry failed to publish a living body with its cached setup");
    host.zombies.setRagdollPalette(0, {glm::mat4(1)});
    base.tick += 3;
    deliver(.1);
    require(actor.removed && !blocked() && !peer.nextPose(host), "Pending corpse left a ghost or bypassed its acknowledgement");
    peer.acknowledge({old->id, old->version});
    const auto next = peer.nextPose(host);
    require(next && next->version > old->version && next->severedJoint == -1,
        "Old acknowledgement suppressed the replacement corpse");
    peer.sent(*next);
    playback.pushPose(client, *next, .11); playback.apply(client, .11);
    peer.acknowledge({next->id, next->version});
    require(!actor.removed && actor.ragdoll && actor.severedJoint == -1 && !blocked() &&
            glm::vec3(actor.transform[3]) == feet, "Replacement corpse has stale geometry or collision");
}
void dogsAcrossAttempts(const Options& options) {
    Scene client(options);
    client.dogs.instances.resize(2);
    Snapshots playback;
    Snapshot first;
    first.tick = 60; first.missionAttempt = 1;
    first.dogs.resize(2);
    first.dogs[0].feet.x = 18;
    first.dogs[1].id = 1; first.dogs[1].dead = true; first.dogs[1].health = 0;
    playback.push(first, 0); playback.apply(client, 0);
    const auto& dogs = client.dogs.instances;
    require(!dogs[0].removed && dogs[1].dead && !dogs[1].removed, "Missing initial dog samples");
    // The setup lane can deliver a new pose before the mission change, and
    // a delayed packet can arrive for an ID omitted from the new snapshot.
    DogState fresh;
    fresh.feet.x = -12;
    playback.pushDogs({63, {fresh}}, .05);
    Snapshot retry;
    retry.tick = 66; retry.missionAttempt = 2;
    playback.push(retry, .1); playback.apply(client, .1);
    require(!dogs[0].removed && dogs[0].root[3].x == -12, "Dog interpolated across attempts or lost its early setup");
    require(dogs[1].removed, "Old dog corpse appeared in the new attempt");
    playback.pushDogs({60, {first.dogs[1]}}, .11);
    playback.apply(client, .11);
    require(dogs[1].removed, "Delayed dog pose restored the previous attempt's corpse");
    fresh.id = 1; fresh.feet.x = 5;
    playback.pushDogs({69, {fresh}}, .15); playback.apply(client, .15);
    require(!dogs[1].dead && !dogs[1].removed && dogs[1].root[3].x == 5,
        "Fresh living dog did not replace the retired corpse");

    Scene host(options);
    host.dogs.instances.resize(1);
    auto& dog = host.dogs.instances.front();
    dog.root[3].x = 120; // Outside the high-frequency update range.
    Replication peer;
    Snapshot base; base.tick = 90;
    require(peer.snapshot(host, {}, base).dogs.size() == 1, "First dog pose missing");
    const auto initial = peer.nextDogs(host, base.tick);
    require(initial.has_value(), "First reliable dog setup missing");
    peer.dogsSent(*initial);
    base.tick += 3;
    require(peer.snapshot(host, {}, base).dogs.empty(), "Distant dog did not use sparse updates");
    peer.resetMission();
    dog.root[3].x = -120;
    base.tick += 3; ++base.missionAttempt;
    const auto restarted = peer.snapshot(host, {}, base);
    require(restarted.dogs.size() == 1 && restarted.dogs.front().feet.x == -120 &&
            peer.nextDogs(host, base.tick).has_value(), "Retry inherited the previous dog's send timer or setup");
}
void retiredBoxes(Scene& scene, const Options& options) {
    scene.boxes->add({0,1,0},{1,1,1});
    scene.boxes->add({2,1,0},{.5f,1,.5f});
    Replication replication;
    Snapshot base; base.tick = 60;
    const auto initial = replication.snapshot(scene,{},base);
    Scene client(options); Snapshots playback;
    playback.push(initial,0); playback.apply(client,0);
    const auto oldBody = client.boxes->prop(0);
    scene.boxes->setPose(0,{0,-32,0},{1,0,0,0});
    scene.boxes->retireBelow(-30);
    base.tick += 60;
    const auto retired = replication.snapshot(scene,{},base);
    require(retired.boxes.size() == 2 && retired.boxes[0].removed && !retired.boxes[1].removed,
            "Server must preserve retired box IDs in snapshots");
    playback.push(retired,1); playback.apply(client,1);
    require(!oldBody.valid() && !client.boxes->active(0) && client.boxes->active(1) &&
            client.boxes->pose(1).halfExtents.x == .25f, "Client retirement must preserve surviving box identities and dimensions");
    Scene late(options); Snapshots latePlayback;
    latePlayback.push(retired,0); latePlayback.apply(late,0);
    require(late.boxes->count() == 2 && !late.boxes->active(0) && late.boxes->active(1),
            "Late joins must reconstruct removed slots without leaving a live body");
    require(scene.boxes->add({4,1,0},{1,1,1}) == 2, "Spawn after retirement must append a new ID");
    base.tick += 60;
    playback.push(replication.snapshot(scene,{},base),2); playback.apply(client,2);
    require(client.boxes->count() == 3 && client.boxes->active(2) && !client.boxes->active(0),
            "Later snapshots must not resurrect retired bodies or shift IDs");
    scene.boxes->unload(1,"house");
    base.tick += 60;
    playback.push(replication.snapshot(scene,{},base),3); playback.apply(client,3);
    require(!client.boxes->active(1),"Dormant boxes must lose client collision bodies");
    scene.boxes->reactivate(1);
    scene.boxes->setPose(1,{8,3,2},{1,0,0,0});
    base.tick += 60;
    playback.push(replication.snapshot(scene,{},base),4); playback.apply(client,4);
    require(!client.boxes->active(0) && client.boxes->active(1) && client.boxes->count()==3 &&
            client.boxes->pose(1).center==glm::vec3(8,3,2) && client.boxes->pose(1).halfExtents.x==.25f,
            "A returning box must reuse its original slot without reviving a retired neighbour");
}
void installHouse(Scene& scene) {
    scene.floorplans.reset();
    scene.collision.reset();
    scene.model=window_fixture::house();
    scene.doors=std::make_unique<viewer::DoorLayer>(viewer::prepareDoorPanels(scene.model),scene.physics);
    scene.collision=std::make_unique<viewer::CollisionWorld>(scene.model,std::vector<viewer::TrunkCollider>{},scene.doors.get());
    scene.collision->enableWindows(scene.model);
    scene.floorplans=std::make_unique<viewer::FloorplanLayer>(scene.model,*scene.doors,*scene.collision);
}
void doorCommands(Options options) {
    options.cars=false;
    Scene scene(options);
    installHouse(scene);
    scene.spawnEye={0,1.7f,7.3f};
    World world(scene);
    const auto outside=world.join();
    const auto inside=world.join();
    auto& indoor=const_cast<ServerPlayer&>(world.players().at(inside));
    indoor.controller.teleport({0,.05f,5});
    for (int i=0;i<6;++i) world.step();
    Command grip;
    grip.objectHandling=true;
    grip.movement.yawDegrees=90;
    const auto hold=[&](bool down) {
        ++grip.sequence;
        grip.left=down;
        world.submit(inside,Commands{{grip}});
        world.step();
    };
    hold(false);
    hold(true);
    require(indoor.interaction.grabbedDoor()==1,"Server door grab fixture failed");
    Command press;
    press.movement.yawDegrees=-90;
    press.contextAction=true;
    press.sequence=1;
    world.submit(outside,Commands{{press}});
    for (int i=0;i<10;++i) hold(true);
    require(std::abs(scene.doors->angle(1))<.02f,"Enter took control from another player's grip");
    hold(false);
    for (int i=0;i<15;++i) world.step();
    require(std::abs(scene.doors->angle(1))<.02f,"A blocked press was replayed after release");
    ++press.sequence;
    world.submit(outside,Commands{{press,press}});
    for (int i=0;i<100;++i) world.step();
    require(scene.doors->angle(1)>1.45f,"Enter did not open released door exactly once");
}
void windowCommands(Options options) {
    options.cars=false;
    Scene scene(options);
    installHouse(scene);
    const auto& layer=*scene.collision->windows();
    scene.spawnEye=layer.leaf(4).center+glm::vec3(0,.2f,1);
    World world(scene);
    auto id=world.join();
    for (int i=0;i<5;++i) world.step(); // Let the startup input buffer expire.
    Command command;
    command.movement.yawDegrees=-90;
    command.left=true;
    command.firearmShot=FirearmShot{0,{}};
    const auto send=[&] {
        ++command.sequence;
        const auto packet=encode(Commands{{command}});
        world.submit(id,std::get<Commands>(decode(packet.data(),packet.size())));
        world.step();
    };
    send();
    require(layer.state(4).broken() && !layer.state(5).broken(),"server missed first glass on explicit actor miss");
    const auto events = world.snapshot(id).sounds;
    require(std::count_if(events.begin(), events.end(), [](const auto& event) {
        return event.kind == SoundKind::impact && event.impact.shatter;
    }) == 1, "The shooter must hear one building pane break in the shot tick");
    command.firearmShot.reset();
    command.objectHandling=true;
    command.left=false;
    command.movement.yawDegrees=-58;
    send();
    command.left=true; command.drag.y=60;
    send();
    require(!world.players().at(id).interaction.grabbedWindow() && !layer.state(5).angle,
            "server let an outside player open the closed neighboring leaf");
    // Normal spawn selection deliberately excludes building interiors.
    id=world.join();
    const auto right=layer.leaf(5).center;
    auto& indoor=const_cast<ServerPlayer&>(world.players().at(id));
    indoor.controller.teleport({right.x,.05f,right.z-.8f});
    for (int i=0;i<5;++i) world.step();
    require(indoor.camera.position().z<right.z,"window test player did not stay inside");
    command={};
    command.objectHandling=true;
    command.movement.yawDegrees=90;
    send();
    command.left=true; command.drag.y=-60;
    send();
    require(world.players().at(id).interaction.grabbedWindow()==5 && layer.state(5).angle &&
            !layer.state(4).angle && layer.leaf(5).center.z<layer.opening(5).center.z,
            "server grip did not swing the neighboring sash inward");
    const auto snapshot=world.snapshot(id);
    require(snapshot.windows.size()==2,"command changes missing from world snapshot");
    const auto actor=std::find_if(snapshot.players.begin(),snapshot.players.end(),[&](const auto& p){return p.id==id;});
    const auto contact=indoor.interaction.panelPoint();
    require(actor!=snapshot.players.end() && actor->grip && actor->grip->space==PlayerGrip::Space::WorldPanel &&
            contact && glm::distance(actor->grip->point,*contact)<.001f,
            "The client's hand needs the live point on the moving sash");
    command.left=false;
    command.drag={};
    send();
    command.objectHandling=false;
    command.contextAction=true;
    send();
    for (int i=0;i<45;++i) world.step();
    require(layer.state(5).angle==9000 && !layer.state(4).angle,"Enter failed to finish opening a released sash");
}
enum class WindowRoute { open, broken, upstairs };
void windowCrossing(Options options,WindowRoute route) {
    options.cars=false;
    Scene server(options),client(options);
    installHouse(server);
    installHouse(client);
    auto& glass=*server.collision->windows();
    const bool drop=route==WindowRoute::upstairs;
    const auto first=drop ? 6u : 4u;
    const auto middle=glass.opening(first).center;
    server.spawnEye=middle+glm::vec3(0,.2f,.8f);
    World world(server);
    const auto id=world.join();
    if (drop) {
        auto& upstairs=const_cast<ServerPlayer&>(world.players().at(id));
        upstairs.controller.teleport({middle.x,3.01f,middle.z-.8f});
    }
    for (auto leaf : {first,first+1}) {
        if (route==WindowRoute::broken) glass.apply({leaf,0,0,128,128});
        else glass.setAngle(leaf,90);
    }
    for (int i=0;i<5;++i) world.step();
    Command jump;
    jump.sequence=1;
    jump.movement={1,0,drop ? 90.f : -90.f,false,true};
    world.submit(id,Commands{{jump}});
    world.step();
    const auto bytes=encode(world.snapshot(id));
    const auto state=std::get<Snapshot>(decode(bytes.data(),bytes.size()));
    const auto& vault=state.players.front().movement.vault;
    require(vault && vault->style()==viewer::PlayerVault::Style::window && std::abs(vault->ledge.x-middle.x)<.001f,
            "Server did not start a climb through the middle");
    Snapshots playback;
    playback.push(state,1);
    playback.apply(client,1);
    client.collision->windows()->setObservers({{server.spawnEye}});
    require(client.collision->lineOfSight(server.spawnEye,middle-glm::vec3(0,0,.8f)),
            "Client retained a solid center after receiving both changed leaves");
    for (int i=0;i<(drop ? 240 : 180);++i) world.step();
    const auto& player=world.players().at(id);
    const auto feet=player.controller.feet();
    require(player.controller.grounded() && (drop ? feet.z>middle.z+.9f : feet.z<middle.z-.9f),
            "Server failed to finish the window crossing");
    require(player.vitals.damageEvents()==(drop ? 1u : 0u),"Expected a single injury only for the upstairs fall");
}
void windows(const Options& options) {
    Scene host(options), client(options);
    auto model=window_fixture::house();
    // Replication only needs the same opening catalog at both ends.
    // Extend it beyond a full snapshot to exercise prefix acknowledgements.
    for (const auto& draw:model.draws) if (draw.name=="building_house_windows") {
        auto& mesh=model.primitives[draw.primitive];
        const auto source=mesh;
        for (std::size_t row=1;row<=maxWindowUpdates/8;++row) {
            for (auto index:source.indices) mesh.indices.push_back(index+mesh.vertices.size());
            for (auto v:source.vertices) {
                v.position.y+=row*6.f;
                mesh.vertices.push_back(v);
            }
        }
    }
    host.collision->enableWindows(model);
    client.collision->enableWindows(model);
    auto& glass=*host.collision->windows();
    auto& copy=*client.collision->windows();
    Replication peer;
    Snapshot base; base.tick=60;
    glass.setAngle(4,31);
    require(peer.snapshot(host,{},base).windows.size()==1,"missing first sash change");
    glass.setAngle(5,67);
    const auto left=glass.leaf(4);
    glass.shatter({4,left.point(-.12f,.1f),1,true},-left.outward,60);
    glass.setAngle(4,0);
    peer.acknowledgeSnapshot(61); // No such offer, first packet dropped.
    base.tick=63;
    const auto retry=peer.snapshot(host,{},base);
    require(retry.windows.size()==2,"lost window changes must retry with latest pose");
    const auto bytes=encode(retry);
    Snapshots playback;
    require(playback.push(std::get<Snapshot>(decode(bytes.data(),bytes.size())),1),"window packet rejected");
    peer.acknowledgeSnapshot(63);
    base.tick=66;
    require(peer.snapshot(host,{},base).windows.empty(),"acknowledged windows repeated");
    glass.setAngle(5,55);
    base.tick=69;
    const auto next=peer.snapshot(host,{},base);
    require(next.windows.size()==1 && next.windows.front().id==5,"unrelated window resent");
    require(playback.push(next,1.1) && !playback.push(retry,1.2),"stale packet accepted");
    playback.apply(client,1.2);
    const auto state=copy.state(4);
    require(state.broken() && state.breakAngle==3100 && !state.angle && state.u==glass.state(4).u &&
            state.v==glass.state(4).v && state.breakTick==60 && !state.outward &&
            !copy.state(5).broken() && copy.state(5).angle==5500,"lost independent sash or impact data");
    require(copy.leaf(5).center==glass.leaf(5).center && copy.leaf(5).center.z<copy.opening(5).center.z &&
            copy.leaf(4,state.breakAngle).center==left.center && left.center.z<copy.opening(4).center.z,
            "client lost the inward pose of the moving or shattered leaf");
    playback.resetConnection(client);
    require(!copy.hasCutouts(),"connection retained old glass");
    Replication late;
    const auto join=late.snapshot(host,{},base);
    playback.push(join,2); playback.apply(client,2);
    require(copy.state(4).broken() && copy.state(5).angle==5500,"late join lost changed windows");
    auto invalid=join;
    invalid.windows.front().angle=9001;
    bool rejected=false;
    try { encode(invalid); } catch (const std::runtime_error&) { rejected=true; }
    require(rejected,"impossible window angle encoded");
    base.tick=72; ++base.missionAttempt;
    glass.reset();
    playback.push(late.snapshot(host,{},base),2.1); playback.apply(client,2.1);
    require(!copy.hasCutouts(),"new attempt kept old glass");
    for (std::uint32_t id=0;id<maxWindowUpdates+2;++id) glass.setAngle(id,10);
    late.resetWindows();
    base.tick+=3;
    auto first=late.snapshot(host,{},base);
    require(first.windows.size()==maxWindowUpdates,"window snapshot cap");
    glass.setAngle(0,0); // Closed while the earlier open state was in flight.
    late.acknowledgeSnapshot(base.tick);
    base.tick+=3;
    auto rest=late.snapshot(host,{},base);
    require(rest.windows.size()==3 && rest.windows.back().id==0 && !rest.windows.back().angle,
            "acknowledging a full batch swallowed pending leaves or newer close");
    playback.push(std::move(first),3); playback.push(std::move(rest),3.1); playback.apply(client,3.1);
    require(!copy.state(0).angle && copy.state(1).angle==1000 && copy.state(maxWindowUpdates+1).angle==1000,
            "late join did not combine multiple batches");
}
void turning(Scene& scene) {
    test_replication::usePlaybackFloor(scene);
    scene.zombies = viewer::ZombieLayer{};
    scene.zombies.assets.emplace_back(); scene.zombies.instances.emplace_back();
    // Normalization deliberately contains a reflection, nonuniform scale and
    // shear: immediate playback must preserve the whole fixed affine transform.
    auto normalization = glm::scale(glm::mat4(1), glm::vec3(-2, 3, 4));
    normalization[1].x = .3f; normalization[3] = {1, 2, 3, 1};
    Snapshot a; a.tick = 60; a.zombies.emplace_back(); a.zombies[0].transform = normalization;
    auto b = a; b.tick = 90;
    b.zombies[0].root = glm::rotate(glm::mat4(1), glm::radians(90.0f), glm::vec3(0, 1, 0));
    b.zombies[0].root[3] = {10, 0, 0, 1};
    b.zombies[0].transform = b.zombies[0].root * normalization;
    Snapshots playback;
    ZombieSetup setup; setup.version = 1; setup.normalization = normalization;
    playback.pushSetups(scene, ZombieSetups{{setup}});
    playback.push(a, 0); playback.apply(scene, 0);
    playback.push(b, .5); playback.apply(scene, .5);
    const auto& instance = scene.zombies.instances[0];
    require(std::abs(glm::length(glm::vec3(instance.transform[0])) - 2) < .0001f &&
        std::abs(glm::length(glm::vec3(instance.transform[2])) - 4) < .0001f,
        "Turning changed zombie size");
    require(std::abs(glm::determinant(glm::mat3(instance.transform)) + 24) < .001f,
        "Turning lost asset reflection/shear");
    require(std::abs(instance.restRoot[3].x - 10) < .001f, "Latest root position retained a playback delay");
    const auto forward = glm::normalize(glm::vec3(instance.restRoot[2]));
    require(std::abs(forward.x - 1) < .001f,
        "Latest rigid turn retained a playback delay");
}
}
int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Test asset argument missing");
        staggeredSnapshots(); pacedSnapshots(); poseProtocol();
        Options options; options.map = argv[1]; options.trees = options.forests = false; options.zombieCount = 0;
        doorCommands(options); windowCommands(options); windows(options);
        for (auto route : {WindowRoute::open,WindowRoute::broken,WindowRoute::upstairs}) windowCrossing(options,route);
        retryWithPendingCorpse(options);
        dogsAcrossAttempts(options);
        Scene scene(options); retiredBoxes(scene, options);
        for (const auto kind : {PhysicalPose::corpse, PhysicalPose::blast, PhysicalPose::vehicle, PhysicalPose::attack})
            poseCadence(scene, kind);
        corpseTransfers(scene); turning(scene);
        std::cout << "Pacing, independent corpse transfers and immediate rigid playback passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
