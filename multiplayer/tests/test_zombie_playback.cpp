#include "client/snapshots.hpp"
#include "playback_floor.hpp"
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
template<class F> void rejects(F run, const char* message) {
    bool rejected = false;
    try { run(); } catch (const std::exception&) { rejected = true; }
    require(rejected, message);
}
void reset(Scene& scene, std::size_t count) {
    scene.zombies = viewer::ZombieLayer{};
    auto& asset = scene.zombies.assets.emplace_back();
    asset.skeleton.resize(1);
    asset.skeleton[0].name = "torso";
    asset.ragdollBones[std::size_t(viewer::RagdollPart::torso)] = 0;
    auto& primitive = asset.model.primitives.emplace_back();
    for (const auto point : {glm::vec3(-1, 0, 0), glm::vec3(1, 0, 0), glm::vec3(0, 2, 0)}) {
        viewer::Vertex vertex; vertex.position = point; primitive.vertices.push_back(vertex);
    }
    primitive.indices = {0, 1, 2};
    asset.animation.resize(1); asset.animation[0].skinning.resize(3);
    for (auto& skin : asset.animation[0].skinning) skin.weights[0] = 1;
    scene.zombies.instances.resize(count);
    for (auto& instance : scene.zombies.instances) instance.removed = true;
    const auto revision = scene.zombies.renderUpdates().since(0).revision;
    scene.zombies.renderUpdates().acknowledge(revision);
}
ZombieSetup setup(std::uint32_t id, std::uint64_t version = 1, float phase = .25f) {
    ZombieSetup result; result.id = id; result.version = version; result.phase = phase;
    return result;
}
Snapshot motion(std::uint64_t tick, std::uint32_t id, float x, std::uint8_t period = 3,
                bool physics = false, float walkSeconds = 0) {
    Snapshot result; result.tick = tick;
    auto& state = result.zombies.emplace_back();
    state.id = id; state.root[3] = {x, 0, 0, 1};
    state.updatePeriodTicks = period; state.dead = physics;
    state.walking = walkSeconds != 0; state.walkSeconds = walkSeconds;
    return result;
}
void woundContents(Scene& scene) {
    using Pose=viewer::ZombieContentPose;
    reset(scene,1);
    Snapshots playback;
    Snapshot initial; initial.tick=30;
    Pose rope{Pose::key(0,Pose::ropeSlot)};
    for (std::size_t i=0;i<rope.points.size();++i) rope.points[i]={float(i)*.09f,1,2};
    initial.woundContents={{Pose::key(0,0),{0,1,2}},{Pose::key(0,Pose::brainSlot),{1,1,2}},rope};
    playback.push(initial,0);
    // Skip rendering the only frame with the final poses.
    Snapshot still; still.tick=33;
    playback.push(still,.05); playback.apply(scene,.05);
    require(scene.zombies.woundContents()==initial.woundContents,"Skipped snapshot lost settled contents");
    Snapshot update; update.tick=36;
    rope.points.back().z+=.03f;
    update.woundContents={rope};
    update.removedWoundContents={initial.woundContents[0].id};
    playback.push(update,.1);
    require(!playback.push(initial,.2),"Stale contents accepted");
    still.tick=39;
    playback.push(still,.2); playback.apply(scene,.4);
    const auto after=scene.zombies.woundContents();
    require(after.size()==2 && after[0]==initial.woundContents[1] && after[1]==rope,
            "Pickup or rope update disturbed the retained brain");
    still.tick=42; ++still.missionAttempt;
    playback.push(still,.45); playback.apply(scene,.45);
    require(scene.zombies.woundContents().empty(),"Mission retained prior contents");
    initial.tick=45; initial.missionAttempt=still.missionAttempt;
    playback.push(initial,.5); playback.apply(scene,.55);
    require(scene.zombies.woundContents()==initial.woundContents,"New mission baseline missing");
    playback.resetConnection(scene);
    require(scene.zombies.woundContents().empty(),"Disconnect left stale wound contents");
    playback.push(Snapshot{},1); playback.apply(scene,1);
    require(scene.zombies.woundContents().empty(),"Reconnect revived previous contents");
}
void persistenceAndExpiry(Scene& scene) {
    reset(scene, 1);
    Snapshots playback;
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    playback.push(motion(60, 0, 2), 0); playback.apply(scene, 0);
    require(!scene.zombies.instances[0].removed, "Initial established motion was hidden");
    Snapshot other; other.tick = 63;
    playback.push(other, .05); playback.apply(scene, .05);
    require(!scene.zombies.instances[0].removed, "Omitted motion incorrectly removed persistent zombie");
    playback.apply(scene, 4.99);
    require(!scene.zombies.instances[0].removed, "Zombie expired before its five-second timeout");
    playback.apply(scene, 5);
    require(scene.zombies.instances[0].removed && playback.trackedZombieIds().empty(),
        "Expired zombie remained tracked or visible");
    playback.push(motion(366, 0, 12), 5.1); playback.apply(scene, 5.1);
    require(!scene.zombies.instances[0].removed && scene.zombies.instances[0].restRoot[3].x == 12 &&
            scene.zombies.instances[0].phase == .25f,
        "Fresh motion did not restore retained metadata without blending expired position");
    require(!playback.push(motion(365, 0, 90), 5.2), "Stale motion batch was accepted");
    playback.apply(scene, 10.2);
    require(scene.zombies.instances[0].removed, "Rejected stale motion extended presence timeout");
}
void incrementalPublication(Scene& scene) {
    reset(scene, 1);
    Snapshots playback;
    const auto& updates = scene.zombies.renderUpdates();
    auto revision = updates.since(0).revision;
    const auto check = [&](double now, bool clockOnly, bool transformOnly = false) {
        playback.apply(scene, now);
        const auto batch = updates.since(revision);
        require(!batch.full && batch.ids && *batch.ids == std::vector<std::size_t>{0} &&
                updates.clockOnly(0) == clockOnly && updates.transformOnly(0) == transformOnly &&
                updates.boundsChanged(0) == !clockOnly,
                "Predicted zombie published the wrong kind of render update");
        revision = batch.revision;
        updates.acknowledge(revision);
    };
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    playback.push(motion(60, 0, 0), 0);
    check(0, false); // First appearance.
    const auto idle = scene.zombies.instances[0].idleSeconds;
    check(.01, true);
    require(scene.zombies.instances[0].idleSeconds > idle, "Idle prediction did not advance");
    auto stained = setup(0, 2);
    stained.bodyStains = 0xff;
    playback.pushSetups(scene, ZombieSetups{{stained}});
    check(.02, false); // Same transform, new appearance.
    playback.push(motion(63, 0, 0, 3, false, .25f), .05);
    check(.05, false); // Same transform, new clip.
    check(.06, true);
    playback.push(motion(66, 0, .1f, 3, false, .3f), .1);
    check(.1, false, true);
    check(.12, false, true); // Predicted movement between snapshots.
}
void independentSlowPrediction(Scene& scene) {
    reset(scene, 1);
    Snapshots playback;
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    playback.push(motion(60, 0, 0, 60, false, .25f), 0); playback.apply(scene, 0);
    playback.push(motion(120, 0, 3, 60, false, 1.25f), 1); playback.apply(scene, 1);
    require(std::abs(scene.zombies.instances[0].restRoot[3].x - 3) < .001f,
        "One-Hz zombie retained an interpolation delay on receiving motion");
    Snapshot empty; empty.tick = 123;
    playback.push(empty, 1.05); playback.apply(scene, 1.5);
    require(std::abs(scene.zombies.instances[0].restRoot[3].x - 4.5f) < .001f &&
            std::abs(scene.zombies.instances[0].walkSeconds - 1.75) < .001,
        "One-Hz zombie did not predict independently of empty world snapshots");
    for (int i = 0; i < 35; ++i) {
        empty.tick = static_cast<std::uint64_t>(126 + i * 3);
        playback.push(empty, 1.1 + i * .05);
        playback.apply(scene, 1.1 + i * .05);
    }
    require(!scene.zombies.instances[0].removed &&
            std::abs(scene.zombies.instances[0].restRoot[3].x - 6) < .001f,
        "Sparse zombie prediction did not hold at its bounded horizon");
}
void nearbyPredictionAndTransit(Scene& scene) {
    reset(scene, 1);
    Snapshots playback;
    auto metadata = setup(0);
    metadata.normalization = glm::scale(glm::mat4(1), {-2, 3, 4});
    metadata.normalization[1].x = .3f;
    playback.pushSetups(scene, ZombieSetups{{metadata}});
    playback.push(motion(60, 0, 0, 3, false, .25f), 0, .02);
    playback.apply(scene, 0);
    playback.push(motion(63, 0, .15f, 3, false, .275f), .05, .02);
    playback.apply(scene, .05);
    const auto& instance = scene.zombies.instances[0];
    require(std::abs(instance.restRoot[3].x - .21f) < .001f &&
            std::abs(instance.walkSeconds - .285) < .001 &&
            std::abs(instance.idleSeconds - 1.07) < .001,
        "Nearby prediction did not include incoming transit or the measured clip rate");
    require(std::abs(playback.animationSeconds() - 1) < .001,
        "Living prediction changed the separate buffered world clock");
    playback.apply(scene, .075);
    require(std::abs(instance.restRoot[3].x - .285f) < .001f &&
            std::abs(instance.walkSeconds - .2975) < .001 &&
            std::abs(glm::determinant(glm::mat3(instance.transform)) + 24) < .001,
        "Predicted frame motion lost clip synchronization or affine normalization");
    playback.apply(scene, .5);
    require(std::abs(instance.restRoot[3].x - .45f) < .001f &&
            std::abs(instance.walkSeconds - .325) < .001 &&
            std::abs(instance.idleSeconds - 1.15) < .001,
        "Packet starvation did not freeze position and both animation clocks together");
    const auto last = instance.restRoot;
    require(!playback.push(motion(62, 0, 10), .51, .5), "Stale motion changed prediction");
    playback.apply(scene, .51);
    require(instance.restRoot == last, "Rejected snapshot changed the prediction clock");
    rejects([&] { playback.push(motion(66, 0, .3f), .6, -1); },
        "Negative network transit estimate was accepted");
}
void delayedAndBurstMotion(Scene& scene) {
    reset(scene, 1);
    Snapshots playback;
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    for (int i = 0; i < 3; ++i) {
        playback.push(motion(60 + i * 3, 0, i * .15f, 3, false, 1 + i * .05f), i * .05);
        playback.apply(scene, i * .05);
    }
    playback.apply(scene, .17);
    const auto& zombie = scene.zombies.instances[0];
    const auto before = zombie.restRoot[3].x;
    const auto walkBefore = zombie.walkSeconds;
    const auto idleBefore = zombie.idleSeconds;
    playback.push(motion(69, 0, .45f, 3, false, 1.15f), .18);
    playback.apply(scene, .18);
    require(zombie.restRoot[3].x > before && std::abs(zombie.restRoot[3].x - before - .03f) < .001f,
        "Delayed packet rewound steady root motion or changed its speed at arrival");
    require(std::abs(zombie.walkSeconds - walkBefore - .01) < .0001 &&
            std::abs(zombie.idleSeconds - idleBefore - .01) < .0001,
        "Delayed packet rewound animation or separated it from root motion");

    playback.apply(scene, .19);
    const auto beforeBurst = zombie.restRoot;
    const auto walkBeforeBurst = zombie.walkSeconds;
    const auto idleBeforeBurst = zombie.idleSeconds;
    playback.push(motion(72, 0, .60f, 3, false, 1.20f), .19);
    playback.push(motion(75, 0, .75f, 3, false, 1.25f), .19);
    playback.apply(scene, .19);
    require(glm::length(glm::vec3(zombie.restRoot[3] - beforeBurst[3])) < .001f &&
            std::abs(zombie.walkSeconds - walkBeforeBurst) < .0001 &&
            std::abs(zombie.idleSeconds - idleBeforeBurst) < .0001,
        "Burst arrivals jumped root or animation at the same presentation time");
    const auto afterBurst = zombie.restRoot;
    playback.apply(scene, .19);
    require(zombie.restRoot == afterBurst, "Applying twice in one frame restarted burst corrections");

    playback.apply(scene, .5);
    const auto held = zombie.restRoot;
    const auto heldWalk = zombie.walkSeconds;
    const auto heldIdle = zombie.idleSeconds;
    playback.apply(scene, .8);
    require(zombie.restRoot == held && zombie.walkSeconds == heldWalk && zombie.idleSeconds == heldIdle,
        "Smoothed clock bypassed per-actor starvation limits");
    for (int i = 0; i < 12; ++i) {
        const double now = .85 + i * .05;
        const auto tick = std::uint64_t(111 + i * 3);
        playback.push(motion(tick, 0, float(tick - 60) / 20, 3, false, float(tick) / 60), now);
        playback.apply(scene, now);
    }
    require(zombie.restRoot[3].x > held[3].x && !zombie.removed &&
            std::abs(zombie.restRoot[3].x - 4.2f) < .05f,
        "Playback failed to resume steady authoritative travel after missing updates");
}
void metadataAndNormalization(Scene& scene) {
    reset(scene, 1);
    Snapshots playback;
    auto first = setup(0);
    first.normalization = glm::scale(glm::mat4(1), glm::vec3(-2, 3, 4));
    first.normalization[1].x = .3f; first.normalization[3] = {1, 2, 3, 1};
    playback.push(motion(60, 0, 0), 0); playback.apply(scene, 0);
    require(scene.zombies.instances[0].removed, "Motion displayed before asset metadata was established");
    playback.pushSetups(scene, ZombieSetups{{first}}); playback.apply(scene, 0);
    auto next = motion(90, 0, 10);
    next.zombies[0].root = glm::rotate(glm::mat4(1), glm::radians(90.f), glm::vec3(0, 1, 0));
    next.zombies[0].root[3] = {10, 0, 0, 1};
    playback.push(next, .5); playback.apply(scene, .5);
    const auto& instance = scene.zombies.instances[0];
    require(std::abs(instance.restRoot[3].x - 10) < .001f &&
            std::abs(glm::length(glm::vec3(instance.transform[0])) - 2) < .001f &&
            std::abs(glm::determinant(glm::mat3(instance.transform)) + 24) < .001f,
        "Immediate motion publication changed root position or fixed affine normalization");
    const auto forward = glm::normalize(glm::vec3(instance.restRoot[2]));
    require(std::abs(forward.x - 1) < .001f,
        "Latest rigid root turn retained a playback delay");
    auto wounded = first; wounded.version = 2; wounded.phase = .75f; wounded.woundMask = {1};
    playback.pushSetups(scene, ZombieSetups{{wounded}}); playback.apply(scene, .5);
    require(instance.phase == .75f && scene.zombies.wounds().find(0) &&
            scene.zombies.wounds().find(0)->vertexMask == std::vector<std::uint8_t>{1},
        "Versioned setup did not publish authoritative wound metadata");
    auto stained = setup(0,3);
    stained.stainsOnly = true; stained.bodyStains = 0xf3ee60;
    rejects([&] { Snapshots{}.pushSetups(scene, ZombieSetups{{stained}}); },
            "Stains without an established setup should be rejected");
    playback.pushSetups(scene, ZombieSetups{{stained}});
    playback.pushSetups(scene, ZombieSetups{{wounded}}); playback.apply(scene, .5);
    require(instance.bodyStains == stained.bodyStains && instance.phase == .75f &&
            scene.zombies.wounds().find(0)->vertexMask == wounded.woundMask,
            "Stain revision or reordered full setup lost the established wound");
    auto cleared = wounded; cleared.version = 4; cleared.woundMask.clear();
    playback.pushSetups(scene, ZombieSetups{{cleared}});
    playback.pushSetups(scene, ZombieSetups{{wounded}}); playback.apply(scene, .5);
    require(!scene.zombies.wounds().find(0) && !instance.bodyStains && instance.phase == .75f,
        "Stale metadata restored an older wound or phase");
    auto bad = setup(0, 4); bad.asset = 1;
    rejects([&] { playback.pushSetups(scene, ZombieSetups{{bad}}); }, "Unknown setup asset was accepted");
    bad = setup(0, 4); bad.normalization[0][3] = 1;
    rejects([&] { playback.pushSetups(scene, ZombieSetups{{bad}}); }, "Projective normalization was accepted");
    bad = setup(0, 6); bad.bodyStains = 0x1000000;
    rejects([&] { playback.pushSetups(scene, ZombieSetups{{setup(0, 5, .1f), bad}}); },
        "Out-of-range body stains were accepted");
    playback.apply(scene, .6);
    require(instance.phase == .75f && !instance.bodyStains, "Rejected setup batch partially changed an actor");
}
void authoredAttackPlayback(Scene& scene) {
    reset(scene, 1);
    auto& asset = scene.zombies.assets[0];
    asset.attackLeftClip = viewer::BakedAnimationClip{"attack_left", 2.3333333f, 71, 0, {}, false};
    Snapshots playback;
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    auto snapshot = motion(60, 0, 0);
    snapshot.zombies[0].walking = false;
    snapshot.zombies[0].attackClip = 1; snapshot.zombies[0].attackSeconds = .4f;
    playback.push(snapshot, 0, .025); playback.apply(scene, .05);
    auto& zombie = scene.zombies.instances[0];
    require(zombie.attackClip == 1 && std::abs(zombie.attackSeconds - .475) < .0001 && !zombie.walking,
        "Attack variant/clock was not reconstructed on the unbuffered server timeline");
    playback.apply(scene, 3);
    require(std::abs(zombie.attackSeconds - asset.attackLeftClip->duration) < .0001,
        "Starved attack playback wrapped instead of holding its final frame");
    playback.push(motion(66, 0, .1f, 3, false, .1f), 3.01); playback.apply(scene, 3.01);
    require(zombie.attackClip == 0, "Locomotion retained an obsolete attack animation");
}
void completePhysicsPoses(Scene& scene) {
    reset(scene, 1);
    Snapshots playback;
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    playback.push(motion(60, 0, 1, 3, true), 0); playback.apply(scene, 0);
    require(scene.zombies.instances[0].removed, "Physics actor displayed without its first complete pose");
    CorpsePose pose; pose.version = 1; pose.bones.resize(1, glm::mat4(1));
    pose.transform[3] = {3, 0, 0, 1}; pose.bones[0][0].x = 2;
    playback.pushPose(scene, pose, .01); playback.apply(scene, .01);
    require(!scene.zombies.instances[0].removed && scene.zombies.instances[0].transform[3].x == 3 &&
            scene.zombies.instances[0].ragdollBones[0][0].x == 2,
        "First physics root and palette were not applied together");
    auto next = pose; next.version = 2; next.transform[3].x = 7; next.bones[0][1].x = .6f;
    playback.pushPose(scene, next, .02); playback.pushPose(scene, pose, .02); playback.apply(scene, .2);
    require(scene.zombies.instances[0].transform[3].x == 7 &&
            scene.zombies.instances[0].ragdollBones[0][1].x == .6f,
        "Physics palettes were blended, reordered or paired with an old root");
    playback.apply(scene, 5);
    next.version = 3; next.transform[3].x = 11;
    playback.pushPose(scene, next, 6); playback.apply(scene, 6);
    require(scene.zombies.instances[0].removed && playback.trackedZombieIds().empty(),
        "A pose-only message resurrected an expired actor");
    playback.push(motion(420, 0, 1, 3, true), 6.1); playback.apply(scene, 6.1);
    require(!scene.zombies.instances[0].removed && scene.zombies.instances[0].transform[3].x == 11,
        "Re-entering actor lost its retained complete physics pose");
}
CorpsePose corpse(std::uint64_t tick, std::uint64_t version, int joint = -1) {
    CorpsePose pose;
    pose.tick = tick; pose.version = version; pose.severedJoint = joint;
    pose.bones.emplace_back(1);
    return pose;
}
enum class Reentry { immediate, later, expired, reconnect };
void reusedCorpseSlot(Scene& scene, Reentry entry) {
    reset(scene, 1);
    scene.zombies.dismembermentAssets.emplace_back().meshes.resize(1);
    Snapshots playback;
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    auto dead = motion(60, 0, 1, 3, true);
    dead.missionAttempt = 2;
    auto pose = corpse(dead.tick, 1, 0);
    playback.push(dead, 0);
    playback.pushPose(scene, pose, 0);
    playback.apply(scene, 0);
    const auto& actor = scene.zombies.instances.front();
    require(actor.ragdoll && actor.severedJoint == 0 && scene.zombies.ragdollCount() == 1,
        "Severed corpse was not published");

    // The next mission can reuse the same ID immediately or only once the
    // player drives close enough to receive the new occupant's motion.
    if (entry == Reentry::later) {
        Snapshot start; start.tick = 63; start.missionAttempt = 3;
        playback.push(start, .05); playback.apply(scene, .05);
        require(actor.removed, "Previous mission's corpse remained visible");
    } else if (entry == Reentry::expired) {
        playback.apply(scene, 5);
        require(actor.removed, "Severed corpse failed to expire");
    } else if (entry == Reentry::reconnect) {
        playback.resetConnection(scene);
        require(actor.removed, "Disconnect left a visible severed corpse");
    }
    auto alive = motion(420, 0, 30);
    alive.missionAttempt = 3;
    playback.push(alive, 6); playback.apply(scene, 6);
    if (entry == Reentry::reconnect) {
        require(actor.removed, "Reconnected actor appeared before receiving a fresh setup");
        playback.pushSetups(scene, ZombieSetups{{setup(0)}});
        playback.apply(scene, 6);
    }
    require(!actor.removed && !actor.hasPhysicalPose() && actor.severedJoint == -1,
        "Living mission replacement inherited severed zombie geometry");
    require(actor.ragdollBones.empty() && scene.zombies.ragdollCount() == 0,
        "Living mission replacement retained its previous corpse palette or registration");
    require(actor.phase == .25f && actor.restRoot[3].x == 30,
        "Reusing a corpse lost the acknowledged setup or new position");

    dead.tick = 423; dead.missionAttempt = 3;
    playback.push(dead, 6.05); playback.apply(scene, 6.05);
    require(actor.removed, "Old severed pose resurrected while waiting for the new death");
    playback.pushPose(scene, corpse(dead.tick, 2), 6.06); playback.apply(scene, 6.06);
    require(!actor.removed && actor.ragdoll && actor.severedJoint == -1 && scene.zombies.ragdollCount() == 1,
        "New intact corpse was not published after slot reuse");
}
void corpseFirstOnRetry(Scene& scene, bool poseFirst) {
    reset(scene, 1);
    scene.zombies.dismembermentAssets.emplace_back().meshes.resize(1);
    Snapshots playback;
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    auto dead = motion(60, 0, 1, 3, true);
    dead.missionAttempt = 1;
    playback.push(dead, 0);
    playback.pushPose(scene, corpse(60, 1, 0), 0);
    playback.apply(scene, 0);
    const auto& actor = scene.zombies.instances.front();
    require(!actor.removed && actor.severedJoint == 0, "Prior corpse was not displayed");

    // The first observation of this ID on retry may already be a death.
    // The reliable pose can beat the first observed snapshot of that attempt.
    auto fresh = corpse(66, 3);
    fresh.transform[3].x = 4;
    if (poseFirst) playback.pushPose(scene, fresh, .1);
    dead.tick = 69; dead.missionAttempt = 2;
    playback.push(dead, .15); playback.apply(scene, .15);
    if (!poseFirst) {
        require(actor.removed, "Retry displayed a previous attempt's corpse without observing a living frame");
        playback.pushPose(scene, corpse(60, 2, 0), .16); playback.apply(scene, .16);
        require(actor.removed, "Delayed pose from the prior mission restored a severed mesh");
        playback.pushPose(scene, fresh, .17); playback.apply(scene, .17);
    }
    require(!actor.removed && actor.ragdoll && actor.severedJoint == -1 && actor.transform[3].x == 4,
        "Fresh corpse arriving out of order lost its mesh or placement");
    playback.apply(scene, 5.2);
    require(actor.removed, "Unobserved corpse stayed visible");
    dead.tick = 381;
    playback.push(dead, 5.35); playback.apply(scene, 5.35);
    require(!actor.removed && actor.transform[3].x == 4 && scene.zombies.ragdollCount() == 1,
        "Re-entering the same attempt lost an acknowledged pose or duplicated a corpse");
}
void attemptBoundaries(Scene& scene) {
    reset(scene, 1);
    Snapshots playback;
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    playback.push(motion(60, 0, 3), 0);
    playback.apply(scene, 0);
    auto retry = motion(63, 0, 5, 3, true);
    retry.missionAttempt = 1;
    auto invalid = retry;
    invalid.zombies.front().updatePeriodTicks = 0;
    rejects([&] { playback.push(invalid, .01); }, "Invalid retry motion was accepted");
    const auto& actor = scene.zombies.instances.front();
    require(!playback.empty() && playback.latest().tick == 60 && playback.trackedZombieIds().size() == 1,
        "Malformed retry discarded the current mission before validation");
    playback.apply(scene, .01);
    require(!actor.removed && !actor.ragdoll && actor.transform[3].x == 3, "Failed retry altered a live actor");
    playback.push(retry, .05);
    playback.pushPose(scene, corpse(61, 8), .06);
    playback.apply(scene, .06);
    require(!actor.removed && actor.ragdoll, "First possible pose of a new mission was dropped");

    // A replacement connection starts its own clock and version sequence.
    playback.resetConnection(scene);
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    playback.pushPose(scene, corpse(3, 1), .07);
    playback.push(motion(3, 0, 0, 3, true), .08);
    playback.apply(scene, .08);
    require(!actor.removed && actor.ragdoll && actor.ragdollBones.size() == 1,
        "Old mission's clock rejected a new connection's first pose");
}
void attackAfterDeath(Scene& scene) {
    reset(scene, 1);
    scene.zombies.dismembermentAssets.emplace_back().meshes.resize(1);
    Snapshots playback;
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    playback.push(motion(60, 0, 0, 3, true), 0);
    playback.pushPose(scene, corpse(60, 1, 0), 0);
    playback.apply(scene, 0);
    const auto& actor = scene.zombies.instances.front();
    auto attack = motion(63, 0, 2);
    attack.zombies.front().activeAttackRevision = 7;
    attack.zombies.front().fallPhase = viewer::ZombieFallPhase::falling;
    playback.push(attack, .05); playback.apply(scene, .05);
    require(!actor.removed && !actor.hasPhysicalPose() && actor.severedJoint == -1,
        "Living attack fallback inherited the old severed mesh");
    require(actor.downed(), "Pending living pose restored a standing blocker");
    auto rig = corpse(63, 2);
    rig.activeAttackRevision = 7;
    rig.transform[3].x = 3;
    playback.pushPose(scene, rig, .06); playback.apply(scene, .06);
    require(actor.activeRagdoll && actor.downed() && !actor.ragdoll && actor.transform[3].x == 3 && !scene.zombies.ragdollCount(),
        "A living physical attack became a corpse");
    auto invalid = corpse(66, 3, 0);
    invalid.activeAttackRevision = 7;
    rejects([&] { playback.pushPose(scene, invalid, .1); }, "Living pose accepted a corpse-only severed joint");
    invalid.activeAttackRevision = 0; invalid.severedJoint = 1;
    rejects([&] { playback.pushPose(scene, invalid, .1); }, "Uninstalled severed variant was accepted");
    invalid = corpse(66, 3); invalid.asset = 1;
    rejects([&] { playback.pushPose(scene, invalid, .1); }, "Pose from an unknown asset was accepted");
    invalid = corpse(66, 3); invalid.bones.clear();
    rejects([&] { playback.pushPose(scene, invalid, .1); }, "Incomplete skeleton was accepted");
    playback.apply(scene, .1);
    require(actor.activeRagdoll && actor.severedJoint == -1 && actor.transform[3].x == 3,
        "Rejected pose modified the last valid attack");
    playback.push(motion(69, 0, 5), .15); playback.apply(scene, .15);
    require(!actor.removed && !actor.downed() && !actor.hasPhysicalPose() && actor.severedJoint == -1 && actor.transform[3].x == 5,
        "Attack recovery published an invalid living mesh");
}
void independentCorpseSlots(Scene& scene) {
    reset(scene, 2);
    scene.zombies.dismembermentAssets.emplace_back().meshes.resize(1);
    Snapshots playback;
    auto injured = setup(0);
    injured.woundMask = {1}; injured.bodyStains = 0xff;
    playback.pushSetups(scene, ZombieSetups{{injured, setup(1)}});
    auto pair = motion(60, 0, 0, 3, true);
    pair.zombies.push_back(motion(60, 1, 1, 3, true).zombies.front());
    playback.push(pair, 0);
    for (std::uint32_t id : {0u, 1u}) {
        auto pose = corpse(60, 1, 0);
        pose.id = id;
        playback.pushPose(scene, pose, 0);
    }
    playback.apply(scene, 0);
    require(scene.zombies.ragdollCount() == 2 && scene.zombies.wounds().find(0), "Pair of corpses missing");
    // New appearance on the reliable lane can arrive before respawn motion.
    auto replacement = setup(0, 2, .5f);
    replacement.bodyStains = 0x20;
    playback.pushSetups(scene, ZombieSetups{{replacement}}); playback.apply(scene, .02);
    playback.push(motion(63, 0, 8), .05); playback.apply(scene, .05);
    playback.pushSetups(scene, ZombieSetups{{injured}});
    playback.pushPose(scene, corpse(60, 2, 0), .06); playback.apply(scene, .06);
    const auto& live = scene.zombies.instances[0];
    const auto& other = scene.zombies.instances[1];
    require(!live.removed && !live.hasPhysicalPose() && live.severedJoint == -1 && !scene.zombies.wounds().find(0) &&
            live.bodyStains == 0x20 && live.phase == .5f, "Stale appearance crossed a respawn");
    require(!other.removed && other.ragdoll && other.severedJoint == 0 &&
            scene.zombies.ragdollIds() == std::vector<std::size_t>{1}, "Respawn corrupted an unrelated corpse");
    playback.push(motion(66, 1, 9), .1); playback.apply(scene, .1);
    require(!other.hasPhysicalPose() && other.severedJoint == -1 && !scene.zombies.ragdollCount(),
        "The second corpse could not be retired after moving in the registry");
}
void smoothPhysicsPoses(Scene& scene, bool compact) {
    reset(scene, 1);
    Snapshots playback;
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    playback.push(motion(60, 0, 0, 3, true), 0);
    const auto push = [&](CorpsePose pose, double now) {
        if (compact) {
            pose.compact = compactRagdollPose(scene.zombies.assets[0], pose);
            require(pose.compact.has_value(), "Prediction fixture failed compact encoding");
        }
        const auto bytes = encode(pose);
        playback.pushPose(scene, std::get<CorpsePose>(decode(bytes.data(), bytes.size())), now);
    };
    CorpsePose first; first.version = 1; first.tick = 60;
    first.bones.push_back(glm::translate(glm::mat4(1), {2, 0, 0}));
    push(first, 0); playback.apply(scene, 0);
    auto next = first; next.version = 2; next.tick = 72; next.transform[3].x = 2;
    push(next, .2); playback.apply(scene, .2);
    auto& instance = scene.zombies.instances[0];
    require(instance.transform[3].x == 0, "First measured ragdoll motion jumped out of its initial held pose");
    playback.apply(scene, .3);
    require(std::abs(instance.transform[3].x - 3) < .001f &&
            std::abs((instance.transform * instance.ragdollBones[0])[3].x - 5) < .001f,
        "Five-Hz ragdoll did not predict root and skin together");
    playback.apply(scene, .35);
    require(std::abs(instance.transform[3].x - 3.5f) < .001f,
        "Same-version predicted palette was not published on the next render frame");
    push(first, .36); playback.apply(scene, .36);
    require(std::abs(instance.transform[3].x - 3.6f) < .001f,
        "Stale pose reset prediction or overwrote newer motion");
    playback.apply(scene, .7);
    const auto frozenVersion = instance.ragdollPoseVersion;
    playback.apply(scene, 1);
    require(std::abs(instance.transform[3].x - 6) < .001f && instance.ragdollPoseVersion == frozenVersion,
        "Starved ragdoll predicted indefinitely or kept uploading a frozen palette");
    next.version = 3; next.tick = 84; next.transform[3].x = 2.5f; next.sleeping = true;
    push(next, 1.1); playback.apply(scene, 1.1);
    require(instance.transform == next.transform, "Sleeping corpse retained predicted motion");
    const auto settledVersion = instance.ragdollPoseVersion;
    playback.apply(scene, 1.5);
    require(instance.ragdollPoseVersion == settledVersion, "Settled corpse kept publishing palettes");
    next.version = 4; next.tick = 180; next.transform[3].x = 4; next.sleeping = false;
    push(next, 2); playback.apply(scene, 2);
    require(instance.transform == next.transform, "Waking corpse interpolated across its idle interval");
}
void changingPhysicsCadence(Scene& scene) {
    reset(scene, 1);
    Snapshots playback;
    playback.pushSetups(scene, ZombieSetups{{setup(0)}});
    playback.push(motion(60, 0, 0, 3, true), 0);
    CorpsePose pose; pose.version = 1; pose.tick = 60; pose.bones.emplace_back(1);
    playback.pushPose(scene, pose, 0); playback.apply(scene, 0);
    pose.version = 2; pose.tick = 72; pose.transform[3].x = 1;
    playback.pushPose(scene, pose, .3); // Arrival jitter must not change measured speed.
    pose.version = 3; pose.tick = 84; pose.transform[3].x = 2;
    playback.pushPose(scene, pose, .3, .05); playback.apply(scene, .35);
    require(std::abs(scene.zombies.instances[0].transform[3].x - 2.5f) < .001f,
        "Batched five-Hz poses used arrival spacing or ignored estimated transit time");
    pose.version = 4; pose.tick = 96; pose.transform[3].x = 50;
    playback.pushPose(scene, pose, .4); playback.apply(scene, .5);
    require(scene.zombies.instances[0].transform == pose.transform,
        "A teleport was extrapolated into an unbounded launch");
}
void populationCapacityAndOrder(Scene& scene) {
    reset(scene, maxZombies);
    Snapshots playback;
    playback.pushSetups(scene, ZombieSetups{{setup(99999), setup(7)}});
    auto first = motion(60, 99999, 1);
    auto low = motion(60, 7, 2);
    first.zombies.push_back(low.zombies.front());
    playback.push(first, 0); playback.apply(scene, 0);
    require(playback.trackedZombieIds() == std::vector<std::uint32_t>({7, 99999}),
        "High stable IDs were truncated or tracked order followed packet order");
    require(!scene.zombies.instances[7].removed && !scene.zombies.instances[99999].removed,
        "High-ID actor was not reconstructed in the full population buffer");
    auto revision = scene.zombies.renderUpdates().since(0).revision;
    scene.zombies.renderUpdates().acknowledge(revision);
    playback.apply(scene, .01);
    const auto changes = scene.zombies.renderUpdates().since(revision);
    require(!changes.full && changes.ids && *changes.ids == std::vector<std::size_t>({7, 99999}),
        "Render-state publication lost ascending stable-ID order");
    Snapshots limited;
    std::uint64_t tick = 3;
    for (std::size_t firstId = 0; firstId <= maxVisibleZombies; firstId += maxZombieUpdatesPerSnapshot) {
        Snapshot batch; batch.tick = tick;
        const auto end = std::min(maxVisibleZombies + 1, firstId + maxZombieUpdatesPerSnapshot);
        for (std::size_t id = end; id-- > firstId;) {
            ZombieState state; state.id = static_cast<std::uint32_t>(id); batch.zombies.push_back(state);
        }
        limited.push(std::move(batch), double(tick) / 60);
        tick += 3;
    }
    const auto& ids = limited.trackedZombieIds();
    require(ids.size() == maxVisibleZombies && std::is_sorted(ids.begin(), ids.end()) &&
            std::binary_search(ids.begin(), ids.end(), 0u) &&
            !std::binary_search(ids.begin(), ids.end(), static_cast<std::uint32_t>(maxZombieUpdatesPerSnapshot - 1)) &&
            std::binary_search(ids.begin(), ids.end(), 10000u),
        "Tracked population exceeded 10000 or did not evict the oldest presence sample");
    auto invalid = motion(tick, static_cast<std::uint32_t>(maxZombies), 0);
    rejects([&] { limited.push(invalid, 1); }, "Motion beyond the global ID capacity was accepted");
}
}
int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Test asset argument missing");
        Options options; options.map = argv[1]; options.trees = options.forests = false; options.zombieCount = 0;
        Scene scene(options);
        test_replication::usePlaybackFloor(scene);
        woundContents(scene);
        persistenceAndExpiry(scene);
        incrementalPublication(scene);
        independentSlowPrediction(scene);
        nearbyPredictionAndTransit(scene);
        delayedAndBurstMotion(scene);
        metadataAndNormalization(scene);
        authoredAttackPlayback(scene); completePhysicsPoses(scene);
        for (auto entry : {Reentry::immediate, Reentry::later, Reentry::expired, Reentry::reconnect})
            reusedCorpseSlot(scene, entry);
        independentCorpseSlots(scene);
        corpseFirstOnRetry(scene, true); corpseFirstOnRetry(scene, false);
        attemptBoundaries(scene);
        attackAfterDeath(scene);
        smoothPhysicsPoses(scene, false); smoothPhysicsPoses(scene, true);
        changingPhysicsCadence(scene);
        populationCapacityAndOrder(scene);
        std::cout << "Persistent sparse zombie playback, setup versions, expiry and ID order passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
