#include "client/remote_locomotion.hpp"
#include "collision_world.hpp"
#include "door_layer.hpp"
#include "floorplan_layer.hpp"
#include "ground_items.hpp"
#include "house_fixture.hpp"
#include "interior_fixture.hpp"
#include "physics_world.hpp"
#include "player_body.hpp"
#include "player_fists.hpp"
#include "player_injury_animation.hpp"
#include "resources.hpp"
#include "vehicle_player.hpp"
#include "vehicle_layer.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
glm::vec3 point(const viewer::PlayerPalette& pose, int bone, glm::vec3 p) {
    return glm::vec3(pose[bone] * glm::vec4(p, 1));
}

void staircase(bool injured) {
    using namespace multiplayer;
    auto model = house_fixture::house(glm::rotate(glm::mat4(1), .53f, glm::vec3(0, 1, 0)));
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), std::make_shared<viewer::PhysicsWorld>());
    viewer::CollisionWorld world(model, {}, &doors);
    viewer::FloorplanLayer layer(model, doors, world);
    doors.setAngle(0, .7f);
    layer.update({doors.panel(0).center});
    require(!layer.stairs().empty(), "Generated house needs a staircase");
    const auto& stair = layer.stairs().front();
    const viewer::CollisionWorld visible(layer.renderModel());
    PlayerPoseSources sources;
    sources.stairs = &layer.stairs();
    RemoteLocomotion playback(VIEWER_PLAYER_GAITS);
    std::vector<PlayerState> players(1);
    players.front().id = 2;
    auto& movement = players.front().movement;
    movement.grounded = true;
    if (injured) movement.injuryMovement = {.75f, .5f, 1, .5f};
    movement.bodyYawDegrees = glm::degrees(std::atan2(stair.uphill.z, stair.uphill.x));
    const auto sample = [&](int frame, float along) {
        movement.feet = stair.bottom + along * stair.uphill;
        movement.feet.y = stair.rampHeight(along) + .05f;
        playback.update(players, 1, frame / 60., world, sources);
    };
    const auto supports = [&] {
        const auto& pose = *playback.palette(2);
        int planted = 0;
        for (int i = 0; i < 2; ++i) {
            const viewer::playerRig::Side leg(i);
            const auto sole = point(pose, leg.foot, {leg.ankle.x, 0, leg.ankle.z});
            const auto step = visible.walkingGroundAt(sole.x, sole.z, sole.y - .002f, sole.y + .002f);
            if (step && pose[leg.foot][1].y > .999f) ++planted;
            require(glm::distance(sole, movement.feet) < .75f, "Remote stair contact stayed at an old position");
        }
        return planted;
    };
    for (int frame = 0; frame < 120; ++frame) {
        sample(frame, .3f + frame * .016f);
        require(supports() >= 1, "Remote walk has no support on the visible staircase");
    }
    const auto frozen = *playback.palette(2);
    playback.update(players, 1, 119 / 60., world, sources);
    require(*playback.palette(2) == frozen, "Paused playback advanced a stair step");
    sample(120, .25f);
    require(supports() == 2, "Correction did not acquire the new stair tread");
    // Same X/Z as the high end of the ramp, one storey below it.
    movement.feet = stair.bottom + (stair.run - .3f) * stair.uphill;
    playback.update(players, 1, 121 / 60., world, sources);
    require(supports() == 2, "Remote player below a staircase snapped upstairs");
}

void aimedHands(const viewer::CollisionWorld& world) {
    using namespace viewer;
    multiplayer::RemoteLocomotion playback(VIEWER_PLAYER_GAITS);
    multiplayer::PlayerState p;
    p.id = 2; p.slot = 2; p.movement.grounded = true;
    p.yaw = p.movement.bodyYawDegrees = 0;
    multiplayer::PlayerPoseSources sources;
    const glm::vec3 support(.4f,1.56f,-.08f), grip(.26f,1.5f,.08f);
    sources.firearmContacts = [&](const auto& player) {
        const glm::vec3 lift(0,.1f * player.firearm.raise,0);
        return HandContacts{PalmContact{support + lift, {}}, PalmContact{grip + lift, {}}};
    };
    const playerRig::Side left(0), right(1);
    for (float raise : {0.f, .5f, 1.f}) {
        p.firearm.raise = raise;
        playback.update({p}, 1, .2 * raise, world, sources);
        const auto pose = *playback.palette(2);
        const auto targets = sources.firearmContacts(p);
        require(glm::distance(point(pose,left.hand,left.palm),targets.left->palm)<.01f &&
                glm::distance(point(pose,right.hand,right.palm),targets.right->palm)<.01f,
                "Both palms must follow the raised firearm");
        playback.update({p}, 1, .2 * raise, world, sources);
        require(*playback.palette(2) == pose, "Resampling a displayed sight changed the pose");
    }
    p.weaponSwitchRemaining = .25f;
    playback.update({p},1,.4,world,sources);
    require(point(*playback.palette(2),left.hand,left.palm).y < 1.4f, "Weapon switch left the support hand aimed");
}

void injuryPoses(const viewer::CollisionWorld& world) {
    using namespace viewer;
    multiplayer::RemoteLocomotion playback(VIEWER_PLAYER_GAITS);
    multiplayer::PlayerState p;
    p.id = 2;
    p.movement.grounded = true;
    const playerRig::Side left(0), right(1);
    const auto remote = [&] {
        playback.clear();
        playback.update({p}, 1, 0, world);
        return *playback.palette(2);
    };
    const auto palm = [](const PlayerPalette& skin, const playerRig::Side& side) {
        return point(skin, side.hand, side.palm);
    };
    const auto healthy = remote();
    p.melee.armInjury = {1, 0};
    const auto hanging = remote();
    require(palm(hanging, left).y < palm(healthy, left).y - .02f &&
            glm::distance(palm(healthy, right), palm(hanging, right)) < .0001f,
            "The injured free arm did not hang independently");
    p.movement.injuryMovement = {.75f, .5f, 1, .5f};
    const auto favorRight = remote();
    p.movement.injuryMovement = {.75f, .5f, .5f, 1};
    const auto favorLeft = remote();
    const auto hip = [](const auto& skin) { return point(skin, playerRig::pelvis, {0,.89f,-.025f}); };
    require(hip(favorRight).x > hip(healthy).x + .01f && hip(favorLeft).x < hip(healthy).x - .01f &&
            favorRight[left.foot] == healthy[left.foot] && favorLeft[right.foot] == healthy[right.foot],
            "Remote limp favored the wrong leg or lost a planted foot");
    p.movement.injuryMovement = {.75f, .5f, .5f, .5f};
    require(glm::distance(hip(remote()), hip(healthy)) < .001f, "Equal leg injuries biased the idle stance");
    p.movement.injuryMovement = {};

    auto physics = std::make_shared<PhysicsWorld>();
    PlayerBody body(physics, 1.7f);
    constexpr glm::vec3 forward{0,0,-1};
    body.follow({0,1.7f,0}, forward, true);
    PlayerHealth health;
    health.addInjury({InjuryBodyPart::LeftElbow, InjuryType::Sprain, .1f, 0, 1});
    const auto first = [&] { return firstPersonPunchMatrices(p.melee, forward); };
    const auto fist = std::size_t(PlayerBodyPart::leftFist);
    body.setGuard(true);
    for (int tick = 0; tick <= 9; ++tick) {
        p.melee = body.pose();
        const auto unhurt = first();
        const auto peer = remote();
        p.melee = body.presentationPose(health);
        const auto local = first();
        const auto other = remote();
        const auto displayed = displayArms(p.melee);
        require(validPlayerBodyPose(displayed) && palm(unhurt, right) == palm(local, right),
                "Lowered fist distorted the arm boxes or displaced the other hand");
        if (tick == 0 || tick == 3) {
            require(palm(local, left).y < palm(unhurt, left).y - .025f &&
                    palm(other, left).y < palm(peer, left).y - .025f &&
                    displayed.parts[fist][3].y < p.melee.parts[fist][3].y - .025f,
                    "Injured arm did not lag the guard raise in every view");
        }
        if (p.melee.guard >= .8f)
            require(unhurt == local && peer == other && displayed.parts == p.melee.parts,
                    "An effective guard must match its contact pose");
        physics->step(1.f/60, [&](float dt) { body.beforeStep(dt); }, [&](float) { body.afterStep(); });
    }
    p.melee = body.presentationPose(health);
    const auto guard = remote();
    const auto raised = first();
    require(!body.block(-forward, false), "Exhaustion absorbed a strike");
    p.melee = body.presentationPose(health);
    const auto broken = remote();
    for (const auto& side : {left, right}) {
        require(side.s * (palm(guard, side).x - palm(broken, side).x) > .06f &&
                side.s * (palm(raised, side).x - palm(first(), side).x) > .06f,
                "A failed block did not knock both arms outward");
    }
    body.setGuard(false);
    require(body.punch(forward, nullptr, PunchStyle::leftHook, playerInjuryArms(health)),
            "Visual break delayed a legal punch");
    bool extended = false;
    for (int tick = 0; tick < 60; ++tick) {
        physics->step(1.f/60, [&](float dt) { body.beforeStep(dt); }, [&](float) { body.afterStep(); });
        p.melee = body.presentationPose(health);
        require(p.melee.guardBreak == 0, "Guard break survived a new physical strike");
        if (glm::distance(body.fistPosition(false), p.melee.eye) < .62f) continue;
        extended = true;
        require(displayArms(p.melee).parts == p.melee.parts &&
                glm::distance(palm(first(), left), body.fistPosition(false)) < .001f,
                "Arm lowering displaced an extended punch");
    }
    require(extended, "Injured punch never reached full extension");
    p.melee = {};
    p.movement.grounded = false;
    p.movement.feet = {0,.94f,.33f};
    p.movement.posture = .96f;
    p.movement.vault = PlayerVault{{0,.002f,.6f}, {0,.8f,0}, {0,.002f,-.94f}, .33f};
    const auto braced = remote();
    p.movement.injuryMovement = {.75f, .5f, .5f, 1};
    p.melee.armInjury = {1, 1};
    require(remote() == braced, "A limp or drooping arm moved a vault contact");
}

void directionChange(const viewer::CollisionWorld& world) {
    using namespace multiplayer;
    RemoteLocomotion playback(VIEWER_PLAYER_GAITS);
    std::vector<PlayerState> players(1);
    players.front().id = 2;
    auto& movement = players.front().movement;
    movement.grounded = true;
    movement.feet = {0, .002f, 0};
    const viewer::playerRig::Side left(0);
    float reach = 1, retract = -1;
    const auto sample = [&](int frame) { playback.update(players, 1, frame / 60., world); };
    // Strafe right at 3 m/s, then reverse after one second.
    for (int frame = 0; frame <= 70; ++frame) {
        movement.feet.x = .05f * std::min(frame, 120 - frame);
        sample(frame);
        if (frame < 20 || frame > 60) continue;
        const auto wrist = point(*playback.palette(2), left.hand, left.wrist);
        reach = std::min(reach, wrist.z);
        retract = std::max(retract, wrist.z);
    }
    require(retract - reach > .15f, "Buffered lateral movement lost its arm swing");
    const auto pivot = *playback.palette(2);
    require(point(pivot, viewer::playerRig::pelvis, {0, .89f, -.025f}).y < .85f,
            "Remote reversal failed to load a leg");
    sample(70);
    require(*playback.palette(2) == pivot, "A paused clock advanced a remote pivot");

    // Correct the reversing player onto a newly joined player's spot.
    // Both must start the next stride free of the pivot and its arm follow-through.
    movement.feet.x += 2.f;
    players.push_back(players.front());
    players.back().id = 3;
    sample(71);
    sample(72);
    require(*playback.palette(2) == *playback.palette(3), "Correction retained a remote pivot");
}

void sprintStop(const viewer::CollisionWorld& world) {
    using namespace multiplayer;
    RemoteLocomotion playback(VIEWER_PLAYER_GAITS);
    std::vector<PlayerState> players(1);
    players.front().id = 2;
    auto& movement = players.front().movement;
    movement.grounded = true;
    movement.feet = {0, .002f, 0};
    playback.update(players, 1, 0, world);
    // Only the buffered positions change. No local input or velocity hint.
    for (int frame = 1; frame <= 100; ++frame) {
        const float speed = std::clamp(.32f * (79 - frame), 0.f, 6.f);
        movement.feet.z -= speed / 60.f;
        playback.update(players, 1, frame / 60., world);
        const auto& pose = *playback.palette(2);
        if (frame == 76) {
            const auto braced = pose;
            require(point(braced, viewer::playerRig::pelvis, {0, .89f, -.025f}).y < .89f,
                    "Remote player did not absorb the sprint stop");
            playback.update(players, 1, frame / 60., world);
            require(*playback.palette(2) == braced, "A paused clock advanced a braking step");
        }
        if (frame < 91) continue;
        for (int i = 0; i < 2; ++i) {
            const viewer::playerRig::Side leg(i);
            const auto sole = point(pose, leg.foot, {leg.ankle.x, 0, leg.ankle.z});
            require(std::abs(sole.y) < .001f && std::abs(sole.z - movement.feet.z) < .03f,
                    "Remote player kept stepping after the sprint stop");
        }
    }
}

void seats(const viewer::CollisionWorld& world) {
    using namespace multiplayer;
    using glm::vec3;
    viewer::VehicleLayer cars(std::make_shared<viewer::PhysicsWorld>());
    cars.add({2, .68f, -4});
    RemoteLocomotion playback(VIEWER_PLAYER_GAITS);
    std::vector<PlayerState> players(4);
    for (std::size_t i = 0; i < players.size(); ++i) {
        auto& p = players[i];
        p.id = 2 + i;
        p.vehicle = 0;
        p.seat = i;
        p.movement.feet = {18, .002f, -11}; // Buffered movement lags the live vehicle.
        p.movement.grounded = true;
    }
    const viewer::playerRig::Side left(0);
    const auto sample = [&](bool steeringRight = false) {
        playback.update(players, 1, 3, world, {&cars});
        for (const auto& p : players) {
            const auto* palette = playback.palette(p.id);
            require(palette, "Missing seated player");
            const auto eye = viewer::vehicleSeat(cars, p.vehicle, p.seat);
            const auto local = [&](int slot, vec3 bind) {
                return glm::inverse(cars.pose(0).chassis.rotation) * (point(*palette, slot, bind) - eye);
            };
            const auto hip = local(left.thigh, left.hip);
            const auto knee = local(left.shin, left.knee);
            const auto ankle = local(left.foot, left.ankle);
            const auto hand = local(left.hand, left.palm);
            const viewer::playerRig::Side right(1);
            const auto other = local(right.hand, right.palm);
            require(glm::length(local(viewer::playerRig::head, {0, 1.7f, .075f})) < .09f &&
                    hip.y < -.74f && hip.y > -.89f && knee.z < hip.z - .35f && ankle.y < knee.y - .28f,
                    "Seated pose missed its eye socket or folded the wrong way");
            require(std::abs(glm::distance(hip, knee) - .43f) < .001f &&
                    std::abs(glm::distance(knee, ankle) - .43f) < .001f, "Seated leg stretched");
            require(p.seat == 0 ? hand.y > -.4f && hand.z < -.35f : hand.y < -.55f && hand.y > knee.y,
                    "Driver and passenger hand placements were not distinct");
            require(steeringRight && p.seat == 0 ? hand.y - other.y > .14f : std::abs(hand.y - other.y) < .006f,
                    "Driver missed a turn or steering moved passenger hands");
        }
    };
    sample();
    auto car = cars.pose(0);
    car.chassis.center = {-8, 4, 12};
    car.chassis.rotation = glm::angleAxis(1.3f, vec3(0,1,0)) * glm::angleAxis(.42f, vec3(0,0,1));
    for (auto& wheel : car.wheels)
        wheel = glm::mat4_cast(car.chassis.rotation) * wheel * glm::mat4_cast(glm::angleAxis(2.2f, vec3(0,1,0)));
    cars.setPose(0, car, {});
    const auto forward = car.chassis.rotation * vec3(0,0,-1);
    for (auto& p : players) p.yaw = glm::degrees(std::atan2(forward.z, forward.x));
    sample(); // Same snapshot clock. Rigid transforms must still follow the chassis.
    const auto steer = car.chassis.rotation * glm::angleAxis(-.34f, vec3(0,1,0)) * glm::inverse(car.chassis.rotation);
    for (int i = 0; i < 2; ++i) car.wheels[i] = glm::mat4_cast(steer) * car.wheels[i];
    cars.setPose(0, car, {});
    sample(true);
    std::swap(players[0].seat, players[3].seat);
    sample(true);
    auto& p = players.front();
    p.vehicle = noVehicle;
    p.seat = noVehicleSeat;
    playback.update(players, 1, 3, world, {&cars});
    require(glm::distance(point(*playback.palette(2), left.foot, left.ankle), p.movement.feet) < .2f,
            "Same-tick vehicle exit retained the seated palette");

    // The shallowest cabins have about a metre from eye level to the floor.
    for (bool driver : {false, true}) {
        const auto seated = viewer::seatedPlayerSkinMatrices({}, {1.01f}, driver);
        const auto ankle = point(seated, left.foot, left.ankle);
        const auto knee = point(seated, left.shin, left.knee);
        require(ankle.y >= -1.01f + .085f && ankle.z < knee.z - .3f &&
                std::abs(glm::distance(knee, ankle) - .43f) < .001f, "Feet penetrated a shallow footwell");
    }
}

void vehicleFits(const viewer::CollisionWorld& world) {
    using namespace multiplayer;
    using glm::vec3;
    const auto fits = viewer::loadPlayerSeatFits(resourceRoot() / "assets/player/seats.json");
    const auto configs = viewer::loadVehicleConfigs(resourceRoot() / "vehicles");
    require(fits.size() == configs.size(), "Player seat fits and vehicle catalog disagree");
    viewer::VehicleLayer cars(std::make_shared<viewer::PhysicsWorld>(), configs);
    RemoteLocomotion playback(VIEWER_PLAYER_GAITS);
    for (std::size_t type = 0; type < configs.size(); ++type) {
        const auto& config = configs[type];
        const auto& fit = fits.at(config.id);
        const auto id = cars.add({float(type) * 5, 0, 0}, 0, type);
        const auto neutral = cars.pose(id);
        std::vector<PlayerState> players(config.seats.size());
        for (std::size_t i = 0; i < players.size(); ++i) {
            auto& p = players[i];
            p.id = 2 + i;
            p.vehicle = id;
            p.seat = i;
        }
        const float tilt = glm::radians(fit.tiltDegrees);
        const vec3 normal(0, std::sin(tilt), std::cos(tilt));
        const auto checkPose = [&](float steering, float lean, float look, float pitch) {
            players.front().movement.lean = lean;
            players.front().yaw = -90.f + look;
            players.front().pitch = pitch;
            playback.update(players, 1, 0, world, {&cars});
            for (const auto& p : players) {
                const auto& palette = *playback.palette(p.id);
                const auto eye = viewer::vehicleSeat(cars, id, p.seat);
                for (int i = 0; i < 2; ++i) {
                    const viewer::playerRig::Side s(i);
                    const auto sole = point(palette, s.foot, {s.ankle.x, 0, s.ankle.z});
                    const float gap = sole.y - eye.y + fit.floorDepth;
                    require(gap >= 0 && gap < .02f, "Shoe missed the vehicle floor");
                    if (p.seat != 0) continue;
                    // Measure the inside of the palm against the rim's outer
                    // edge. A centre-to-centre match buries the hand in it.
                    const auto pad = s.palm + vec3(-s.s * .025f, 0, 0);
                    const auto radius = point(palette, s.hand, pad) - eye - fit.wheelCenter;
                    const auto facing = glm::mat3(palette[s.hand]) * vec3(-s.s, 0, 0);
                    const auto grip = fit.wheelOrientation(steering) * vec3(-s.s, 0, 0);
                    require(std::abs(glm::length(radius) - (fit.wheelRadius + .015f)) < .001f &&
                            std::abs(glm::dot(normal, radius)) < .001f &&
                            glm::distance(radius, grip * (fit.wheelRadius + .015f)) < .001f &&
                            glm::dot(facing, glm::normalize(radius)) < -.999f,
                            "Driver palm detached from the tilted rim");
                }
            }
        };
        for (int step = -12; step <= 12; ++step) {
            const auto turn = glm::mat4_cast(glm::angleAxis(.05f * step, vec3(0,1,0)));
            auto car = neutral;
            for (int i = 0; i < 2; ++i) car.wheels[i] = turn * neutral.wheels[i];
            cars.setPose(id, car, {});
            checkPose(.05f * step, 0, step * 1.5f, 0);
            for (float lean : {-1.f, 1.f})
                for (float look : {-68.f, 68.f})
                    for (float pitch : {-45.f, 55.f}) checkPose(.05f * step, lean, look, pitch);
        }
    }
}

void grips(const viewer::CollisionWorld& world) {
    using namespace multiplayer;
    using glm::vec3;
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer boxes(physics);
    viewer::GroundItems items(physics);
    const auto box = boxes.add({0,1.4f,-.5f}, {.4f,.26f,.22f});
    RemoteLocomotion playback(VIEWER_PLAYER_GAITS);
    std::vector<PlayerState> players(1);
    auto& p = players.front();
    p.id = 2;
    p.movement.grounded = true;
    p.holdingProp = true;
    p.grip = PlayerGrip{PlayerGrip::Space::Box, box, {-.155f,.03f,.11f}};
    const auto sample = [&](double time) { playback.update(players, 1, time, world, {nullptr,&boxes,&items}); };
    const auto palm = [&](int i) {
        const viewer::playerRig::Side side(i);
        return point(*playback.palette(2), side.hand, side.palm);
    };
    sample(1);
    require(glm::distance(palm(0), boxes.pointState(box, p.grip->point).point) < .002f &&
            std::abs(palm(1).z + .39f) < .002f && palm(1).x > .1f, "Hands missed the two box contacts");
    const auto holding = *playback.palette(2);
    p.melee.armInjury = {1, 1};
    sample(1);
    require(*playback.palette(2) == holding, "Injuries moved a planted two-handed grip");
    const auto anchor = p.grip->point;
    p.grip->point = {};
    sample(1);
    require(palm(0).x < 0 && palm(1).x > 0 && std::abs(palm(0).z + .39f) < .002f,
            "Centre grip buried the palm or crossed the arms");
    p.grip->point = anchor;
    const auto feet = (*playback.palette(2))[viewer::playerRig::Side(0).foot];
    const viewer::playerRig::Side right(1);
    vec3 last(0,0,-1);
    for (int step = 0; step < 15; ++step) {
        boxes.setPose(box, {-.005f * step, 1.4f, -.5f}, glm::quat(1,0,0,0));
        sample(1);
        const auto facing = glm::mat3((*playback.palette(2))[right.hand]) * vec3(1,0,0);
        require(glm::dot(last, facing) > .99f, "Supporting hand flipped across a box corner");
        last = facing;
    }
    boxes.setPose(box, {.02f,1.39f,-.46f}, glm::angleAxis(.55f, vec3(0,1,0)));
    sample(1);
    require(glm::distance(palm(0), boxes.pointState(box, p.grip->point).point) < .002f &&
            (*playback.palette(2))[viewer::playerRig::Side(0).foot] == feet,
            "A moving box slipped through the palm or advanced the gait");
    const viewer::playerRig::Side left(0);
    const auto inward = glm::mat3((*playback.palette(2))[left.hand]) * vec3(-1,0,0);
    require(glm::dot(inward, boxes.pose(box).rotation * vec3(0,0,-1)) > .999f,
            "Box rotation left the palm facing the old surface");
    boxes.retire(box);
    sample(1.3);
    require(glm::distance(palm(0), vec3(-.155f,1.43f,-.39f)) > .05f, "Retired box retained a grip");

    viewer::ItemInventoryConfig config{"Parcel","equipment",1,1};
    config.model.massKg = .6f;
    const auto id = items.add(viewer::Item("parcel", config, {}, {}), 0, {}, {-.14f,1.36f,-.4f}, {},
                              glm::angleAxis(-.5f, vec3(0,1,0)));
    p.grip = PlayerGrip{PlayerGrip::Space::GroundItem, id, {.02f,0,.06f}};
    sample(1.5);
    require(glm::distance(palm(0), items.prop(id)->pointState(p.grip->point).point) < .002f,
            "Hand missed the item-local grip");
    p.grip = PlayerGrip{PlayerGrip::Space::World, 0, {-.18f,1.4f,-.42f}};
    sample(1.55);
    require(glm::distance(palm(0), p.grip->point) < .002f, "World contact was transformed twice");
    const auto standing = *playback.palette(2);
    p.grip->point = {-.16f,1.10f,-.68f};
    sample(1.55);
    const auto& reaching = *playback.palette(2);
    require(glm::distance(palm(0), p.grip->point) < .002f &&
            reaching[viewer::playerRig::pelvis][3].y < standing[viewer::playerRig::pelvis][3].y - .02f &&
            reaching[left.foot] == standing[left.foot] && reaching[right.foot] == standing[right.foot],
            "A low remote grip failed to engage the hips over fixed feet");
    p.holdingProp = false;
    p.grip.reset();
    for (int i = 1; i <= 12; ++i) sample(1.55 + i * .02);
    require(palm(0).y < 1.1f && palm(1).y < 1.1f, "Prop release left an arm attached");
}

void carryTray(const viewer::CollisionWorld& world) {
    using namespace multiplayer;
    using glm::vec3;
    viewer::GroundItems source(std::make_shared<viewer::PhysicsWorld>());
    viewer::GroundItems replica(std::make_shared<viewer::PhysicsWorld>(), true);
    viewer::ItemInventoryConfig config{"Tray", "equipment", 3, 2};
    viewer::ItemModelPart part;
    part.name = "tray";
    part.material = "wood";
    part.size = {.4f, .06f, .2f};
    config.model.parts.push_back(part);
    const viewer::Item tray("tray", config, {}, {});
    // Both sets of fingers face forward and the palms face each other.
    const auto handle = [](float sign) {
        const vec3 fingers(0,0,-1), inward(-sign,0,0);
        return viewer::ItemGrip{{.2f * sign, 0, 0},
            glm::quat_cast(glm::mat3(glm::cross(fingers, inward), fingers, inward))};
    };
    const auto held = tray.withCrafting(config.model, {handle(-1), handle(1)});
    const auto id = source.add(held, 0, {}, {0, 1.32f, -.38f});
    auto states = source.poses();
    RemoteLocomotion playback(VIEWER_PLAYER_GAITS);
    PlayerState p;
    p.id = 2;
    p.movement.grounded = true;
    p.holdingProp = true;
    p.grip = PlayerGrip{PlayerGrip::Space::GroundItem, id, held.grips()[0].position};
    const auto sample = [&](double t) {
        playback.update({p}, 1, t, world, {nullptr, nullptr, &replica});
        return *playback.palette(2);
    };
    auto& body = states.front().body;
    for (int frame = -15; frame <= 15; ++frame) {
        body.rotation = glm::angleAxis(frame * .021f, vec3(0,1,0)) * glm::angleAxis(frame * .024f, vec3(0,0,1));
        replica.synchronize(states);
        const auto palette = sample(1); // The prop keeps moving on a paused player clock.
        for (int i = 0; i < 2; ++i) {
            const viewer::playerRig::Side s(i);
            const auto& grip = held.grips()[i];
            const auto expected = body.rotation * grip.rotation;
            const auto palm = point(palette, s.hand, s.palm);
            const auto fingers = glm::normalize(palm - point(palette, s.hand, s.wrist));
            const auto inward = glm::mat3(palette[s.hand]) * vec3(-s.s, 0, 0);
            require(glm::distance(palm, body.center + body.rotation * grip.position) < .001f &&
                    glm::dot(fingers, expected * vec3(0,1,0)) > .999f &&
                    glm::dot(inward, expected * vec3(0,0,1)) > .999f,
                    "A palm slipped or twisted on the moving tray");
        }
    }
    const viewer::playerRig::Side left(0), right(1);
    p.grip->point.y += .02f;
    const auto nearby = sample(1);
    require(glm::distance(point(nearby, left.hand, left.palm), body.center + body.rotation * p.grip->point) < .001f &&
            glm::distance(point(nearby, right.hand, right.palm), body.center + body.rotation * held.grips()[1].position) < .001f,
            "A grab near a handle snapped to its centre or lost the support hand");
    p.grip->point = {-.12f, 0, .1f};
    for (int i = 1; i < 10; ++i) sample(1 + .02 * i);
    const auto free = sample(1.2);
    require(glm::distance(point(free, left.hand, left.palm), body.center + body.rotation * p.grip->point) < .001f &&
            point(free, right.hand, right.palm).y < 1.1f, "An off-handle grab retained the authored pair");
    p.grip->point = held.grips()[0].position;
    states.front().entry.item = tray.withCrafting(config.model, {handle(-1), handle(-1)});
    replica.synchronize(states);
    const auto single = sample(1.35);
    require(point(single, right.hand, right.palm).y < 1.1f, "Coincident handles attracted both palms");
    states.front().entry.item = held;
    body.center.z = -1.5f;
    replica.synchronize(states);
    const auto extended = sample(1.5);
    for (const auto& s : {left, right}) {
        const auto shoulder = point(extended, s.arm, s.shoulder);
        const auto wrist = point(extended, s.hand, s.wrist);
        require(glm::distance(shoulder, wrist) < .57f && glm::distance(shoulder, wrist) > .54f,
                "Unreachable tray stretched an arm");
    }
    replica.synchronize({});
    const auto missing = sample(1.8);
    // Until the holding flag clears, a missing replica must give the same
    // general reach as a player with no item-specific contact.
    p.grip.reset();
    require(!replica.rootBody(id) && missing == sample(2.1), "Retired tray retained a contact");
}
} // namespace

int main() try {
    using namespace multiplayer;
    viewer::Model model;
    model.materials.emplace_back();
    interior_fixture::quad(model, {-30,0,-30}, {-30,0,30}, {30,0,30}, {30,0,-30}, "terrain");
    interior_fixture::bounds(model);
    const viewer::CollisionWorld world(model);
    staircase(false);
    staircase(true);
    aimedHands(world);
    injuryPoses(world);
    directionChange(world);
    sprintStop(world);
    seats(world);
    vehicleFits(world);
    grips(world);
    carryTray(world);
    RemoteLocomotion playback(VIEWER_PLAYER_GAITS);
    std::vector<PlayerState> players(maxPlayers);
    for (std::size_t i = 0; i < players.size(); ++i) {
        auto& p = players[i];
        p.id = static_cast<std::uint32_t>(i + 1);
        p.movement.feet = {float(i) * 2.f, .002f, 0};
        p.movement.grounded = true;
    }
    const auto sample = [&](double t) { playback.update(players, 1, t, world); };
    sample(1);
    require(!playback.palette(1), "First-person player received a remote body");
    const viewer::playerRig::Side left(0);
    const auto sole = [&](std::uint32_t id) {
        return point(*playback.palette(id), left.foot, {left.ankle.x, 0, left.ankle.z});
    };
    const auto fixed = sole(2);
    float lift = 0;
    for (int frame = 1; frame <= 60; ++frame) {
        for (auto& p : players) if (p.id > 2) p.movement.feet.z -= .01f * p.id;
        std::reverse(players.begin(), players.end());
        sample(1 + frame / 60.);
        lift = std::max(lift, sole(7).y);
        require(glm::distance(sole(2), fixed) < .0001f, "Reordered remote players shared foot locks");
        const auto old = *playback.palette(7);
        sample(1 + frame / 60.);
        require(*playback.palette(7) == old, "Stalled snapshot clock advanced a pose");
    }
    require(lift > .03f && sole(7).z < -3.4f, "Walking player never stepped away from spawn");
    auto& p = players[1];
    const auto rest = *playback.palette(2);
    p.movement.lean = 1;
    p.pitch = 30;
    sample(2.01);
    const auto head = [](const auto& m) { return point(m, viewer::playerRig::head, {0, 1.7f, .06f}); };
    require(glm::distance(sole(2), fixed) < .0001f && glm::distance(head(rest), head(*playback.palette(2))) > .2f,
            "Leaning should move the head and keep feet still");

    p.vehicle = 0;
    sample(2.02);
    require(!playback.palette(2), "Seated player kept walking");
    p.vehicle = noVehicle;
    p.movement.lean = p.pitch = 0;
    p.movement.feet.x += .3f;
    sample(2.03);
    require(std::abs(sole(2).x - fixed.x - .3f) < .001f, "Vehicle exit retained locks");
    p.movement.feet.z = 19;
    sample(2.04);
    require(std::abs(sole(2).z - 19) < .1f, "Teleport retained locks");
    p.movement.feet.z = 0;
    sample(.01);
    require(std::abs(sole(2).z) < .1f, "Clock reset retained locks");

    const auto standing = *playback.palette(2);
    const auto planted = sole(2);
    p.movement.posture = .01f;
    players[2].movement.stance = viewer::PlayerStance::Prone;
    players[2].movement.posture = 2;
    players[3].movement.posture = 1;
    players[3].movement.stance = viewer::PlayerStance::Crouched;
    players[4].health = 0;
    players.pop_back();
    sample(.02);
    for (const auto id : {5, 8}) require(!playback.palette(id), "Dead or absent player kept a rig");
    require(playback.palette(2) && playback.palette(3) && playback.palette(4), "Stance change dropped the rig");
    require(glm::distance(head(standing), head(*playback.palette(2))) < .025f &&
            head(*playback.palette(3)).y < .45f && head(*playback.palette(4)).y < 1.1f,
            "Remote rig ignored continuous posture");
    p.movement.stance = viewer::PlayerStance::Prone;
    p.movement.posture = 1.36f;
    sample(.04);
    const auto partial = head(*playback.palette(2));
    sample(.06);
    require(partial.y > .55f && partial.y < .85f && glm::distance(partial, head(*playback.palette(2))) < .015f,
            "Partially blocked stance completed on the playback clock");

    p.movement.posture = 0;
    p.movement.stance = viewer::PlayerStance::Standing;
    p.yaw = -40;
    p.pitch = 25;
    sample(.08);
    const auto& look = *playback.palette(2);
    const auto chest = glm::vec3(look[viewer::playerRig::chest][2]);
    const auto face = glm::vec3(look[viewer::playerRig::head][2]);
    require(face.x > .5f && face.y > .2f && chest.x > .08f && chest.x < face.x &&
            glm::distance(sole(2), planted) < .001f, "View turn did not lead chest independently of feet");

    p.yaw = -90;
    p.pitch = 0;
    const auto palm = [&](const viewer::playerRig::Side& side) {
        return point(*playback.palette(2), side.hand, side.palm);
    };
    const viewer::playerRig::Side right(1);
    p.holdingProp = true;
    for (int j = 1; j <= 14; ++j) sample(.08 + .02 * j);
    require(palm(left).z < -.32f && palm(right).z < -.32f, "Prop reach did not raise both hands");
    p.holdingProp = false;
    p.handInventoryActive = true;
    sample(.38);
    require(palm(right).z < -.32f, "Inventory grip dropped the hand pose");
    p.handInventoryActive = false;
    p.melee.enabled = true;
    const auto hand = [&](int i, float distance) {
        const auto fist = static_cast<std::size_t>(i ? viewer::PlayerBodyPart::rightFist : viewer::PlayerBodyPart::leftFist);
        const auto target = p.movement.feet + glm::vec3(i ? .21f : -.21f, 1.45f, -distance);
        auto& parts = p.melee.parts;
        parts[fist] = parts[fist - 1] = glm::mat4(1);
        parts[fist][3] = {target, 1};
        parts[fist - 1][3] = {target + glm::vec3(0, -.10f, .09f), 1};
        return target;
    };
    const auto goal = hand(0, .48f);
    const auto other = hand(1, .24f);
    for (int j = 1; j <= 12; ++j) sample(.38 + .02 * j);
    require(playback.palette(2) && glm::distance(palm(left), goal) < .001f &&
            glm::distance(palm(right), other) < .001f && glm::distance(sole(2), planted) < .001f,
            "Physical hand targets detached or reset the lower body");
    hand(0, 1.45f);
    sample(.64);
    const auto& stretched = *playback.palette(2);
    const auto shoulder = point(stretched, left.arm, left.shoulder);
    const auto elbow = point(stretched, left.arm, left.elbow);
    const auto wrist = point(stretched, left.hand, left.wrist);
    require(glm::distance(shoulder, wrist) < .57f && glm::distance(shoulder, wrist) > .54f &&
            glm::distance(elbow, point(stretched, left.forearm, left.elbow)) < .001f,
            "Out-of-reach hand stretched or disconnected a limb");
    p.melee.enabled = false;
    sample(.65);
    require(glm::distance(palm(left), wrist) < .18f, "Hand snapped out of a physical pose");
    for (int j = 1; j <= 10; ++j) sample(.65 + .02 * j);
    require(palm(left).y < 1.1f && glm::distance(sole(2), planted) < .001f, "Pose release displaced feet or stuck");
    p.movement.posture = 2;
    p.melee.enabled = true;
    const auto elevated = p.movement.feet + glm::vec3(-.2f, .29f, -.23f);
    auto& parts = p.melee.parts;
    parts[static_cast<std::size_t>(viewer::PlayerBodyPart::leftFist)][3] = {elevated, 1};
    parts[static_cast<std::size_t>(viewer::PlayerBodyPart::leftLowerArm)][3] =
        {elevated + glm::vec3(-.02f, -.05f, .1f), 1};
    sample(1.05);
    require(palm(left).y < .1f && palm(right).y < .1f, "Prone guard overrode the arm supports");
    p.melee.striking = 1;
    sample(1.11);
    require(glm::distance(palm(left), elevated) < .002f && palm(right).y < .1f,
            "Active hand displaced the opposite supporting arm");
    p.melee = {};
    p.movement.feet.x += 8.f;
    sample(1.12);
    require(palm(left).y < .1f && std::abs(palm(left).x - p.movement.feet.x) < .4f,
            "Teleport retained an upper body target");
    require(playback.palette(6) && playback.palette(7), "Other players lost their rigs");
    // Join mid-vault with a resting guard and the view turned away from the
    // ledge. Neither the raised hands nor head tracking should move the wrists.
    p.movement = {};
    p.movement.feet = {0,.94f,.33f};
    p.movement.posture = .96f;
    p.movement.vault = viewer::PlayerVault{{0,.002f,.6f}, {0,.8f,0}, {0,.002f,-.94f}, .33f};
    p.melee.enabled = true;
    hand(0, .35f);
    hand(1, .35f);
    p.yaw = -25;
    p.pitch = 30;
    sample(1.42);
    for (const auto& arm : {left, right}) {
        const auto plantedWrist = point(*playback.palette(2), arm.hand, arm.wrist);
        require(glm::distance(plantedWrist, glm::vec3(-arm.s * .21f, .846f, -.06f)) < .005f,
                "Resting guard or look direction broke vault support");
    }
    p.movement.feet = {0,1.12f,.34f};
    p.movement.vault = viewer::PlayerVault{{0,.002f,.7f}, {0,1.45f,0}, {0,1.452f,-.6f}, .36f, true};
    sample(1.70);
    for (const auto& arm : {left, right}) {
        const auto plantedWrist = point(*playback.palette(2), arm.hand, arm.wrist);
        require(glm::distance(plantedWrist, glm::vec3(-arm.s * .21f, 1.496f, -.06f)) < .005f,
                "Joining during the pull-up lost a high ledge contact");
    }
    p.movement.feet = {0,.6f,.345f};
    p.movement.posture = 0;
    p.movement.vault = viewer::PlayerVault{{0,.002f,.7f}, {0,2.1f,0}, {0,2.102f,-.6f},
                                            viewer::PlayerVault::hangProgress, true};
    p.melee.striking = 1;
    for (double time : {2., 2.05, 2.1}) {
        sample(time);
        for (const auto& arm : {left, right}) {
            const auto wrist = point(*playback.palette(2), arm.hand, arm.wrist);
            require(glm::distance(wrist, glm::vec3(-arm.s * .21f, 2.146f, -.06f)) < .005f,
                    "Joining mid-hang lost a wrist to an outstanding hand action");
        }
    }
    playback.clear();
    require(!playback.palette(6) && !playback.palette(7), "Reconnect retained actors");
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
