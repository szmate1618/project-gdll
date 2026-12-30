#include "client/remote_locomotion.hpp"
#include "server/punch_history.hpp"
#include "client/snapshots.hpp"
#include "interior_fixture.hpp"
#include "physics_world.hpp"
#include "player_body.hpp"
#include "weapons.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace multiplayer;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Snapshot packet(int index) {
    Snapshot snapshot;
    snapshot.tick = 600 + 3 * index;
    PlayerState p;
    p.id = 2;
    p.movement.feet = {0,.002f,-.15f * index};
    p.movement.horizontalVelocity = {0,-3};
    p.movement.grounded = true;
    snapshot.players.push_back(p);
    return snapshot;
}

void lossAndBursts(Scene& scene, const viewer::CollisionWorld& floor, int rate) {
    Snapshots stream;
    RemoteLocomotion rig(VIEWER_PLAYER_GAITS);
    const auto arrival = [](int i) {
        // Lose two adjacent updates. Later, three updates arrive together.
        if (i >= 26 && i <= 28) return 1.4;
        return i * .05 + ((i == 9 || i == 34) ? .035 : 0.);
    };
    double previous = 10, peakLag = 0, peakStep = 0;
    int packetIndex = 0;
    glm::vec3 previousHand{};
    const viewer::playerRig::Side left(0);
    for (int frame = 0; frame <= 4 * rate; ++frame) {
        const double now = double(frame) / rate;
        while (arrival(packetIndex) <= now + 1e-8) {
            const int i = packetIndex++;
            if (i == 14 || i == 15) continue;
            const double last = stream.playerSeconds();
            require(stream.push(packet(i), now), "Valid player snapshot rejected");
            stream.apply(scene,now); // The receive loop can run several times in one render.
            if (i == 27 || i == 28)
                require(last == stream.playerSeconds(), "Burst advanced the player clock twice");
        }
        stream.apply(scene,now);
        const double seconds = stream.playerSeconds();
        peakLag = std::max(peakLag, stream.animationSeconds() - seconds);
        peakStep = std::max(peakStep, (seconds - previous) * rate);
        require(seconds >= previous && seconds <= stream.latest().tick / 60. + 1e-8,
                "Player time reversed or ran ahead of the server");
        if (frame > rate / 4)
            require(seconds > previous, "Two dropped packets froze a running player");
        const auto& player = stream.players().front();
        require(std::abs(player.movement.feet.z + 3 * (seconds - 10)) < .0001,
                "Regular travel drifted away from the buffered stride");
        rig.update(stream.players(), 1, seconds, floor);
        const auto& pose = *rig.palette(2);
        const auto hand = glm::vec3(pose[left.hand] * glm::vec4(left.palm,1));
        if (frame > rate / 4)
            require(glm::distance(hand, previousHand) * rate < 12.f, "Late updates snapped a running arm");
        previousHand = hand;
        previous = seconds;
    }
    require(peakLag > .01 && peakStep <= 1.151 && std::abs(previous - 13.9) < .01,
            "Player clock skipped or failed to repay buffered time");
    // Run completely out of data. A stale packet must not release the pose.
    for (int frame = 1; frame <= rate / 2; ++frame) {
        stream.apply(scene,4 + double(frame) / rate);
        rig.update(stream.players(),1,stream.playerSeconds(),floor);
    }
    const auto frozen = *rig.palette(2);
    require(!stream.push(packet(77),4.51), "A stale player packet rewound playback");
    stream.apply(scene,4.52);
    rig.update(stream.players(),1,stream.playerSeconds(),floor);
    require(stream.playerSeconds() == 14 && *rig.palette(2) == frozen, "Starvation extrapolated a pose");

    auto resumed = packet(91);
    resumed.players.front().movement.feet.x = 8;
    stream.push(resumed,4.55);
    stream.apply(scene,4.55);
    rig.update(stream.players(),1,stream.playerSeconds(),floor);
    RemoteLocomotion fresh(VIEWER_PLAYER_GAITS);
    fresh.update(resumed.players,1,stream.playerSeconds(),floor);
    require(*rig.palette(2) == *fresh.palette(2), "A long gap retained the old foot locks or arm swing");
    // A hard correction is allowed to replace a frozen pose even when
    // multiple messages were processed during the same render frame.
    auto warp = resumed.players;
    warp.front().movement.feet.x = -6;
    rig.update(warp,1,stream.playerSeconds(),floor);
    fresh.clear();
    fresh.update(warp,1,stream.playerSeconds(),floor);
    require(*rig.palette(2) == *fresh.palette(2), "A same-time teleport left a stale player body");
    stream.resetConnection(scene);
    require(stream.players().empty(), "Disconnected player remained visible");
    auto restart = packet(0);
    restart.tick = 3;
    stream.push(restart,4.6);
    stream.apply(scene,4.6);
    require(stream.playerSeconds() == .05 && stream.animationSeconds() == .05,
            "Reconnection inherited an old mission clock");
    auto retry = packet(1);
    retry.tick = 6;
    retry.missionAttempt = 2;
    stream.push(retry,4.65);
    stream.apply(scene,4.65);
    require(stream.playerSeconds() == .1 && stream.players().front().movement.feet == retry.players.front().movement.feet,
            "New mission reused the last stride");
    std::cout << rate << " Hz, peak playback rate " << peakStep << ", peak lag "
              << peakLag * 1000 << " ms, final error " << std::abs(previous - 13.9) * 1000 << " ms\n";
}

void firearmRaise() {
    auto a = packet(0), b = packet(1);
    a.players.front().slot = b.players.front().slot = 1;
    b.players.front().firearm = {1, {.002f, -.004f}};
    PlayerPlayback playback;
    playback.sample({a,b}, 601.5, 0);
    const auto pose = playback.players().front().firearm;
    require(pose.raise == .5f && pose.slope == glm::vec2(.001f,-.002f),
            "The remote grip and sight did not move together between packets");
    a.players.front().slot = 0;
    playback.sample({a,b}, 601.5, 0);
    require(playback.players().front().firearm.raise == 1, "Blended a different weapon's grip into the new mount");
}

void corrections() {
    // At the midpoint the first player has a 24 cm lateral correction
    // while his neighbour continues straight. IDs switch order every frame.
    std::deque<Snapshot> frames;
    for (int i = 0; i < 5; ++i) {
        auto frame = packet(i);
        auto& p = frame.players.front();
        auto neighbour = p;
        neighbour.id = 3;
        neighbour.movement.feet.x = -2;
        if (i >= 2) p.movement.feet.x = .24f;
        p.melee.enabled = true;
        p.melee.eye = p.movement.feet + glm::vec3(0,1.7f,0);
        for (auto& m : p.melee.parts) {
            m = glm::mat4(1);
            m[3] = glm::vec4(p.melee.eye, 1);
        }
        p.grip = PlayerGrip{PlayerGrip::Space::World, 0, {.3f,1.f,-.6f}};
        frame.players.push_back(neighbour);
        if (i % 2) std::reverse(frame.players.begin(),frame.players.end());
        frames.push_back(std::move(frame));
    }
    PlayerPlayback playback;
    playback.sample(frames,606,0);
    const auto& shown = playback.players();
    const auto& p = shown.back();
    require(p.id == 2 && p.movement.feet.x > .12f && p.movement.feet.x < .20f &&
            std::abs(p.movement.feet.z + .3f) < .0001f && shown.front().movement.feet.x == -2,
            "Correction was not spread over adjacent frames or crossed IDs");
    require(p.melee.eye.x == p.movement.feet.x && p.melee.parts[0][3].x == p.movement.feet.x &&
            p.grip && p.grip->point.x == .3f, "Correction detached the body or moved a world grip");
    playback.sample(frames,609,.05);
    require(std::abs(playback.players().front().movement.feet.x - .24f) < .0001f,
            "Correction left a lasting offset");

    // A later packet must not rewrite the final pose that was visible
    // before it arrived, even when it brings a change of direction.
    PlayerPlayback late;
    std::deque<Snapshot> starvation{packet(0),packet(1)};
    late.sample(starvation,603,0);
    const auto held = late.players().front().movement.feet;
    starvation.push_back(packet(2));
    starvation.back().players.front().movement.feet.x += .2f;
    late.sample(starvation,603,0);
    require(late.players().front().movement.feet == held, "Late endpoint moved on a stopped clock");

    for (int kind = 0; kind < 5; ++kind) {
        auto broken = frames;
        auto& before = broken[1].players.back();
        if (kind == 0) before.vehicle = 0;
        if (kind == 1) before.health = 0;
        if (kind == 2) before.movement.feet.x = 15;
        if (kind == 3) before.movement.grounded = false;
        if (kind == 4) broken[1].players.pop_back();
        PlayerPlayback isolated;
        isolated.sample(broken,606,0);
        require(isolated.players().back().movement.feet.x == .24f,
                "Correction crossed a seat change, death, teleport, flight or departure");
    }
}
void roofJump() {
    std::deque<Snapshot> frames{packet(0),packet(1),packet(2)};
    for (int i = 0; i < 3; ++i) {
        auto& motion = frames[i].players.front().movement;
        motion.feet.z = -1.25f * i; // 25 m/s over consecutive 50 ms samples
        motion.grounded = i < 2;
        motion.horizontalVelocity = motion.vehicleCarry = {0,-25};
    }
    for (const int tick : {601,602,604,605}) {
        PlayerPlayback playback;
        playback.sample(frames,tick,0);
        const auto& motion = playback.players().front().movement;
        viewer::FPSController body;
        body.restoreMovement(motion);
        require(std::abs(body.feet().z + (tick - 600) * 25.f / 60) < .001f &&
                motion.vehicleCarry == glm::vec2(0,-25),
                "A fast ride and jump from a car was presented as a series of teleports");
    }
}

// Sample a real 60 Hz solve through the same encoding and buffered playback
// as observers. Every alignment of a strike to the 20 Hz snapshot is tested.
void punchPlayback(const viewer::CollisionWorld& floor) {
    using namespace viewer;
    const auto physics = std::make_shared<PhysicsWorld>();
    const glm::vec3 eye(0,1.702f,0), look(0,0,-1);
    RemoteLocomotion rig(VIEWER_PLAYER_GAITS);
    for (auto style : {PunchStyle::straight, PunchStyle::rightHook, PunchStyle::leftHook, PunchStyle::rising}) {
        const int hand = punchRight(style,true) ? 1 : 0;
        const auto fist = std::size_t(hand ? PlayerBodyPart::rightFist : PlayerBodyPart::leftFist);
        PlayerBody body(physics,1.7f);
        body.follow(eye,look,true);
        const auto target = eye + look * body.estimatedPunchReach();
        std::vector<PlayerBodyPose> reference;
        for (int tick=0; tick<=90; ++tick) {
            if (tick==12) require(body.punch(look,&target,style),"Punch playback setup failed");
            physics->step(1.f/60,[&](float dt){body.beforeStep(dt);},[&](float){body.afterStep();});
            reference.push_back(body.pose());
        }
        for (int phase=0; phase<3; ++phase) {
            std::deque<Snapshot> frames;
            PunchHistory path;
            for (int tick=0; tick<=90; ++tick) {
                path.record(tick+100, reference[tick]);
                if (tick % 3 != phase) continue;
                Snapshot snapshot;
                snapshot.tick = tick+100;
                auto& p = snapshot.players.emplace_back();
                p.id=2; p.slot=punchSlot; p.movement.feet={0,.002f,0}; p.movement.grounded=true;
                p.yaw=p.movement.bodyYawDegrees=-90;
                p.melee=reference[tick];
                p.punchSamples=path.samples(snapshot.tick);
                const auto bytes=encode(snapshot);
                frames.push_back(std::get<Snapshot>(decode(bytes.data(),bytes.size())));
            }
            rig.clear();
            PlayerPalette idle;
            float peakTurn=0, peakShift=0;
            for (int tick=phase; tick<80; ++tick) {
                PlayerPlayback playback;
                playback.sample(frames,100+tick,tick/60.);
                const auto& player=playback.players().front();
                const glm::vec3 actual(player.melee.parts[fist][3]);
                const float error = glm::distance(actual,glm::vec3(reference[tick].parts[fist][3]));
                if (!(error < .001f)) throw std::runtime_error("Punch style " + std::to_string(int(style)) +
                    ", snapshot phase " + std::to_string(phase) + ", tick " + std::to_string(tick) +
                    ", playback error " + std::to_string(error) + " metres");
                rig.update(playback.players(),1,tick/60.,floor);
                const auto& pose=*rig.palette(2);
                if (tick==10) idle=pose;
                if (tick<12 || tick>30) continue;
                const playerRig::Side side(hand);
                const auto palm=glm::vec3(pose[side.hand]*glm::vec4(side.palm,1));
                require(glm::distance(palm,actual)<.002f,"Arm missed buffered palm during weight transfer");
                for (int i=0;i<2;++i) {
                    const playerRig::Side leg(i);
                    require(glm::distance(idle[leg.foot][3],pose[leg.foot][3])<.003f,
                            "Stationary strike moved a planted foot");
                }
                const auto hips=playerRig::pelvis;
                peakTurn=std::max(peakTurn,glm::distance(idle[hips][0],pose[hips][0]));
                const glm::vec4 centre(0,.89f,-.025f,1);
                peakShift=std::max(peakShift,glm::distance(idle[hips]*centre,pose[hips]*centre));
            }
            require(peakTurn>.1f && peakShift>.025f, "Punch did not turn the hips and load the feet");
            // A dropped packet leaves six ticks between full poses. Never
            // stretch two recent samples across this longer interval.
            auto a=frames[4], b=frames[6];
            PlayerPlayback gap;
            gap.sample({a,b},a.tick+3,0);
            require(glm::distance(gap.players().front().melee.parts[fist][3],
                    .5f*(a.players.front().melee.parts[fist][3]+b.players.front().melee.parts[fist][3])) < .0001f,
                    "Interpolation crossed a packet gap with unrelated arm samples");
        }
    }
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) throw std::runtime_error("Missing test scene");
    Options options;
    options.map = argv[1];
    options.trees = options.forests = false;
    options.zombieCount = 0;
    Scene scene(options, {}, std::nullopt, SceneRole::Replica);
    viewer::Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model, {-30,0,-30}, {-30,0,30}, {30,0,30}, {30,0,-30}, "terrain");
    interior_fixture::bounds(model);
    const viewer::CollisionWorld floor(model);
    firearmRaise();
    corrections();
    roofJump();
    punchPlayback(floor);
    for (int rate : {30,60,120,144}) lossAndBursts(scene,floor,rate);
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
