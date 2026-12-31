#include "collision_world.hpp"
#include "course.hpp"
#include "fps_controller.hpp"
#include "player_locomotion.hpp"
#include "player_rig.hpp"
#include "player_model.hpp"
#include "player_fists.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace viewer;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void checkGlove(const PlayerFistMesh& parts, int hand) {
    const auto& arm = parts.arms[hand];
    const auto clothed = [](const auto& v) { return v.garment.a == 1; };
    const auto cuffCount = std::count_if(arm.begin(), arm.end(), clothed);
    require(cuffCount > 0 && cuffCount < int(arm.size()), "Cuff must end on the forearm");
    for (const auto& v : arm) {
        require(std::abs(glm::dot(v.weights, glm::vec4(1)) - 1.f) < 1e-5f, "Invalid cuff weights");
        require(std::isfinite(glm::length(v.position)), "Invalid cuff position");
    }
    // Both fist poses must share all eight positions AND joint bindings
    // with the cuff. A rest-pose-only match would split under wrist rotation.
    std::vector<glm::vec3> seam;
    for (const auto* mesh : {&parts.open[hand], &parts.closed[hand]}) {
        require(std::all_of(mesh->begin(), mesh->end(), clothed), "Skin inside a glove");
        std::vector<glm::vec3> shared;
        for (const auto& v : *mesh) {
            const auto match = [&](const auto& a) {
                return a.position == v.position && a.joints == v.joints && a.weights == v.weights && clothed(a);
            };
            if (std::any_of(arm.begin(), arm.end(), match) &&
                std::find(shared.begin(), shared.end(), v.position) == shared.end())
                shared.push_back(v.position);
        }
        require(shared.size() == 8, "Detached glove seam");
        if (seam.empty()) seam = shared;
        else require(std::is_permutation(shared.begin(), shared.end(), seam.begin()), "Fist changed wrist seam");
    }
}

void packagedModel() {
    // Packaged games have neither a loose human.gdr nor a development key.
    const auto skin = playerModel({},{});
    require(skin.size() == 3888, "Missing full player mesh");
    glm::vec3 low(2), high(-2);
    for (const auto& v : skin) {
        low = glm::min(low,v.position);
        high = glm::max(high,v.position);
    }
    require(std::abs(low.y)<.001f && std::abs(high.y-1.8f)<.001f && low.x<-.28f && high.x>.28f,
            "Packaged player has the wrong proportions");
    const PlayerFistMesh parts(skin, parsePlayerOutfit("work"));
    require(std::none_of(parts.torso.begin(), parts.torso.end(), [](const auto& v) { return v.garment.a != 0; }),
            "Gloves must not cover the player's painted body");
    for (int i=0; i<2; ++i) {
        require(!parts.arms[i].empty() && !parts.open[i].empty() && !parts.closed[i].empty(),
                "The packaged player must include both arms and both hand poses");
        checkGlove(parts, i);
    }
    // Same geometry, different corner order. Never apply the packed model's
    // offsets to an incompatible override or leave a hole where its cuff was.
    auto other = skin;
    std::rotate(other.begin(), other.begin() + 3, other.end());
    const PlayerFistMesh bare(other, parsePlayerOutfit("winter,longsleeve,jeans"));
    for (const auto& v : bare.torso)
        require(!v.garment.a, "Applied an incompatible body fit");
    auto count = bare.torso.size();
    for (int i = 0; i < 2; ++i) {
        count += bare.arms[i].size() + bare.open[i].size();
        for (const auto* part : {&bare.arms[i], &bare.open[i], &bare.closed[i]})
            for (const auto& v : *part)
                require(!v.garment.a, "Applied an incompatible glove fit");
    }
    require(count == skin.size(), "Lost skin triangles when skipping an incompatible glove fit");
}

const PlayerGaits& clips() {
    static const PlayerGaits library(VIEWER_PLAYER_GAITS);
    return library;
}

glm::vec3 elbowDirection(const PlayerGaitPose& pose, int side) {
    return pose.hips * pose.chest * pose.sides[side].arm * glm::vec3(0, -1, 0);
}

void swimmingPose(const CollisionWorld& world) {
    PlayerLocomotion motion(clips());
    FPSState state;
    state.water.swimming = true;
    state.posture = 1;
    state.feet = {0,4,0};
    motion.reset(state,world);
    glm::vec3 previous{};
    float range = 0;
    for (int i=0; i<120; ++i) {
        if (i>=60) state.feet.z -= .02f;
        motion.update(1.f/60,state,world);
        const auto& pose = motion.pose();
        const auto skin = playerSkinMatrices(pose,{});
        const auto head = glm::vec3(skin[playerRig::head]*glm::vec4(0,1.7f,.04f,1));
        require(std::abs(head.y-state.feet.y-1)<.12f, "Swim head left the controller waterline");
        for (const auto& leg : pose.legs)
            require(!leg.planted && std::abs(glm::distance(leg.knee,leg.ankle)-.43f)<.001f &&
                    std::abs(glm::distance(leg.knee,leg.hip)-.43f)<.001f, "Swimmer planted or stretched a leg");
        const auto elbow = elbowDirection(pose.gait,0);
        if (i==60) previous=elbow;
        if (i>60) range=std::max(range,glm::distance(elbow,previous));
    }
    require(range>.5f, "Swimming arm stroke was frozen");
}

void gaitSampling() {
    const auto& library = clips();
    const auto idle = library.sample(0, 0, 0);
    const auto breathing = library.sample(0, .5f, .65);
    require(glm::distance(elbowDirection(idle, 0), elbowDirection(breathing, 0)) > .01f,
            "Idle pose stayed frozen");
    for (const float speed : {1.15f, 3.f, 6.f}) {
        const auto left = library.sample(speed, 0, 0);
        const auto right = library.sample(speed, .5f, 0);
        require(elbowDirection(left, 0).z < elbowDirection(right, 0).z &&
                elbowDirection(right, 1).z < elbowDirection(left, 1).z,
                "Arm swing must oppose the leading leg");
        require(left.sides[0].lift < .05f && right.sides[1].lift < .05f,
                "Source ankle above floor at contact marker");
        for (int i = 0; i < 2; ++i) {
            const auto before = library.sample(speed, .99999f, 0);
            require(glm::distance(elbowDirection(left, i), elbowDirection(before, i)) < .001f,
                    "Discontinuity at wrap");
            const auto slower = library.sample(speed - .001f, .32f, 1);
            const auto faster = library.sample(speed + .001f, .32f, 1);
            require(glm::distance(elbowDirection(slower, i), elbowDirection(faster, i)) < .001f,
                    "Discontinuity at gait boundary");
        }
    }
}

void postureSampling() {
    const auto& library = clips();
    require(library.hasPostures(), "Missing low gait library");
    const auto walk = library.sample(1, .125f, 0, {1, 0}, 1);
    const auto back = library.sample(1, .125f, 0, {-1, 0}, 1);
    require(walk.sides[1].pitch > .1f && back.sides[1].pitch < 0 &&
            glm::distance(elbowDirection(walk, 0), elbowDirection(back, 0)) > .2f,
            "Crouched backstep reused the forward swing");
    const auto left = library.sample(1, .25f, 0, {0, -1}, 1);
    const auto right = library.sample(1, .75f, 0, {0, 1}, 1);
    require(left.sway.x > .05f && left.sway.x == -right.sway.x &&
            left.sides[1].lift == right.sides[0].lift && left.sides[0].lift == 0,
            "Crouched sidestep mirrored the wrong contact");
    const auto low = library.sample(0, 0, .9, {}, 1);
    require(low.sway.y > .009f && glm::distance(low.sway, library.sample(0, .3f, 4.5, {}, 1).sway) < .0001f,
            "Crouch idle lost its breathing cycle");
    const auto rest = library.prone(0, 0, 0);
    const auto stroke = library.prone(.25f, 0, 1);
    require(glm::distance(elbowDirection(rest, 0), elbowDirection(library.prone(.25f, .95, 0), 0)) > .01f &&
            stroke.sway.x < -.038f && library.prone(.75f, 0, 1).sway.x == -stroke.sway.x &&
            library.prone(1, 0, 1).sides[0].lift > .046f && library.prone(.5f, 0, 1).sides[1].lift > .046f,
            "Crawl did not alternate the shoulder roll and recovering leg");
}

void directionalSampling() {
    const auto& library = clips();
    for (float speed : {1.15f, 2.4f, 3.5f, 5.25f}) {
        for (int tick = 0; tick < 40; ++tick) {
            const float phase = tick / 40.f;
            const auto left = library.sample(speed, phase, 0, {0,-1});
            const auto right = library.sample(speed, phase + .5f, 0, {0,1});
            require(glm::distance(left.sway, right.sway * glm::vec2(-1, 1)) < .0001f,
                    "Mirrored shuffle moved weight toward the wrong foot");
            for (int i = 0; i < 2; ++i) {
                const auto arm = elbowDirection(right, 1 - i) * glm::vec3(-1, 1, 1);
                require(glm::distance(elbowDirection(left, i), arm) < .0001f &&
                        std::abs(left.sides[i].lift - right.sides[1 - i].lift) < .0001f,
                        "Right strafe lost its opposite-side contact");
            }
        }
        for (const auto direction : {glm::vec2(0,-1), glm::vec2(0,1), glm::vec2(-1,0)}) {
            const auto start = library.sample(speed, 0, 0, direction);
            const auto other = library.sample(speed, .5f, 0, direction);
            const auto end = library.sample(speed, .99999f, 0, direction);
            require(start.sides[0].lift < .001f && other.sides[1].lift < .001f &&
                    glm::distance(elbowDirection(start, 0), elbowDirection(end, 0)) < .001f,
                    "Directional cycle missed a touchdown or popped at wrap");
            const auto slow = library.sample(.001f, .22f, .43, direction);
            const auto idle = library.sample(0, .22f, .43);
            require(glm::distance(elbowDirection(slow, 0), elbowDirection(idle, 0)) < .001f,
                    "Directional clip flipped idle at rest");
        }
    }
    const auto original = library.sample(3, .24f, 0);
    auto left = original, right = original;
    require(library.applyPivot(left, .16f, false) && library.applyPivot(right, .16f, true) &&
            left.sway.x > .04f && right.sway.x < -.04f && left.sway.y < -.15f,
            "Pivot did not load the chosen leg");
    for (int i = 0; i < 2; ++i)
        require(std::abs(left.sides[i].pitch - original.sides[i].pitch) < .0001f &&
                std::abs(right.sides[i].lift - original.sides[i].lift) < .0001f,
                "Pivot overwrote a moving ankle track");
    require(!library.applyPivot(left, .5f, false), "Pivot never released");
}

void motionSearch() {
    const auto& index = clips().motionIndex();
    PlayerMotionQuery query;
    query.phase = .2f;
    query.velocity = {3, 0};
    query.pose.hipVelocity = {3, 0, 0};
    query.pose.feet[0] = {{.10f, -.115f, 0}, {}, true};
    query.pose.feet[1] = {{-.21f, .115f, .14f}, {5, 0, 1}, false};
    const auto steady = index.search(query, {});
    require(steady.velocity.x > 0 && steady.velocity.y == 0 && steady.turnRate == 0,
            "Straight travel matched a turn or shuffle");
    query.acceleration = 10;
    PlayerMatchDiagnostics match;
    const auto accelerating = index.search(query, {}, &match);
    const auto near = match.predicted[0] - match.reference[0];
    const auto far = match.predicted[1] - match.reference[1];
    require(match.selected.sameTrack(accelerating) && match.frame >= 0 &&
            std::abs(match.predicted[0].x - .608f) < .0001f &&
            std::abs(match.predicted[1].x - 1.6f) < .0001f &&
            std::abs(match.pathCost - 6 * glm::dot(near, near) - 3 * glm::dot(far, far)) < .0001f &&
            match.switchCost == .24f && match.poseCost > 0 && std::isfinite(match.total()),
            "Inspector costs or trajectory differ from winning search");
    index.search(query, accelerating, &match);
    require(match.switchCost == 0 && match.selected.sameTrack(accelerating),
            "Continuing clip retained the switching cost");
    query.acceleration = -19;
    const auto stopping = index.search(query, {});
    require(stopping.velocity.x < steady.velocity.x && steady.velocity.x < accelerating.velocity.x,
            "Pose search ignored predicted acceleration or braking");
    query.acceleration = 0;
    for (float turn : {-2.f, 2.f}) {
        query.turnRate = turn;
        require(index.search(query, {}).turnRate * turn > 0, "Pose search missed the future facing");
    }
    // Keep trajectory and stride clock identical, move the support foot
    // behind the hips and the swinging foot ahead of them.
    query.turnRate = 0;
    query.pose.feet[0].position.x = -.25f;
    query.pose.feet[1].position.x = .18f;
    const auto later = index.search(query, {});
    require(later.sameTrack(steady) && later.phaseOffset > steady.phaseOffset + .03f,
            "Same trajectory always picked the same pose regardless of foot positions");
    for (const auto velocity : {glm::vec2{0,3.5f}, glm::vec2{0,-3.5f}, glm::vec2{-2.4f,0}, glm::vec2{2,2}}) {
        query.velocity = velocity;
        query.pose = {};
        query.pose.hipVelocity = {velocity, 0};
        const auto choice = index.search(query, {});
        require(glm::dot(glm::normalize(choice.velocity), glm::normalize(velocity)) > .99f,
                "Motion search used the wrong travel direction");
    }
}

struct Trial {
    const CollisionWorld& world;
    FPSController player, reference;
    PlayerLocomotion motion{clips()};
    float dt, drift = 0;
    int lifts[2]{};

    Trial(const CollisionWorld& scene, int rate, float x = 0, float z = 3)
        : world(scene), dt(1.f / rate) {
        require(player.spawn({x, 1.7f, z}, world), "Player spawn failed");
        reference.restoreMovement(player.movementState());
        motion.reset(player.movementState(), {world, &locomotion::stairs()});
    }

    const PlayerLocomotionPose& tick(FPSInput input = {}) {
        player.update(dt, input, world);
        reference.update(dt, input, world);
        const auto before = motion.pose();
        motion.update(dt, player.movementState(), {world, &locomotion::stairs()});
        require(player.feet() == reference.feet() && player.eyePosition() == reference.eyePosition(),
                "Presentation changed the controller or camera path");
        const auto& pose = motion.pose();
        const auto matrices = playerSkinMatrices(pose);
        auto point = [&](int slot, glm::vec3 p) { return glm::vec3(matrices[slot] * glm::vec4(p, 1)); };
        for (int i = 0; i < 2; ++i) {
            const auto& leg = pose.legs[i];
            const playerRig::Side s(i);
            require(glm::distance(point(s.thigh, s.hip), leg.hip) < .0001f &&
                    glm::distance(point(s.thigh, s.knee), point(s.shin, s.knee)) < .0001f &&
                    glm::distance(point(s.shin, s.ankle), point(s.foot, s.ankle)) < .0001f &&
                    glm::distance(point(s.foot, {s.ankle.x, 0, s.ankle.z}), leg.foot.sole) < .0001f,
                    "Skinned leg lost contact with the IK chain");
            require(glm::distance(point(s.collar, s.shoulder), point(s.arm, s.shoulder)) < .0001f &&
                    glm::distance(point(s.arm, s.elbow), point(s.forearm, s.elbow)) < .0001f &&
                    glm::distance(point(s.forearm, s.wrist), point(s.hand, s.wrist)) < .0001f,
                    "Retargeted arm separated at a joint");
            const auto& old = before.legs[i];
            if (old.planted && !leg.planted) ++lifts[i];
            if (old.planted && leg.planted)
                drift = std::max(drift, glm::distance(leg.foot.sole, old.foot.sole));
            require(drift < .0001f, "Planted foot slid");
            require(std::abs(glm::distance(leg.knee, leg.hip) - .43f) < .001f &&
                    std::abs(glm::distance(leg.knee, leg.ankle) - .43f) < .001f,
                    "Knee solver changed segment length");
        }
        return pose;
    }
};

void postures(const CollisionWorld& world, int rate, bool injured = false) {
    Trial t(world, rate, 0, 12);
    PlayerUpperBody body;
    if (injured) {
        PlayerHealth health;
        health.addInjury({InjuryBodyPart::LeftAnkle, InjuryType::Sprain, .1f, 0, 1});
        t.player.setMovementHealth(health);
        t.reference.setMovementHealth(health);
        body.armInjury = {.5f, 1.f};
    }
    FPSInput input;
    input.crouch = true;
    const auto crown = [&](const auto& pose) {
        return glm::vec3(playerSkinMatrices(pose, body)[playerRig::head] * glm::vec4(0, 1.8f, .04f, 1));
    };
    const auto stand = t.motion.pose();
    for (int j = 0; j < rate / 2; ++j) {
        const auto& pose = t.tick(input);
        for (int i = 0; i < 2; ++i)
            require(glm::distance(pose.legs[i].foot.sole, stand.legs[i].foot.sole) < .001f,
                    "Crouching moved a stationary ankle");
    }
    const auto squat = t.motion.pose();
    require(squat.posture == 1 && crown(squat).y > .95f && crown(squat).y < 1.11f &&
            squat.pelvis.y < .48f && squat.legs[0].knee.z < squat.pelvis.z - .23f,
            "Crouch did not fold at the hips and knees");
    input.forward = 1;
    for (int j = 0; j < rate * 2; ++j) {
        const auto& pose = t.tick(input);
        require(crown(pose).y < 1.14f && (pose.legs[0].planted || pose.legs[1].planted),
                "Crouch walk rose to standing or lost support");
    }
    require(t.lifts[0] >= 2 && t.lifts[1] >= 2, "Crouch walk never alternated feet");
    input.forward = 0;
    for (int j = 0; j < rate / 2; ++j) t.tick(input);
    const auto transition = [&](int frames) {
        input.toggleProne = true;
        for (int j = 0; j < frames; ++j) {
            const auto before = t.motion.pose();
            const auto& pose = t.tick(input);
            input.toggleProne = false;
            require(glm::distance(crown(before), crown(pose)) < .07f &&
                    glm::distance(pose.pelvis, before.pelvis) < .06f, "Stance transition snapped");
            for (int i = 0; i < 2; ++i)
                require(glm::distance(before.legs[i].knee, pose.legs[i].knee) < 8.f / rate,
                        "Knee flipped during stance transition");
        }
    };
    transition(rate / 4);
    require(t.motion.pose().posture > 1.35f && t.motion.pose().posture < 1.6f, "Skipped partial prone");
    transition(rate / 2);
    require(t.motion.pose().posture == 1, "Reversal did not restore crouch");
    transition(rate);
    const auto prone = t.motion.pose();
    const auto anchor = t.player.feet();
    require(prone.posture == 2 && crown(prone).y > .32f && crown(prone).y < .46f &&
            std::abs(crown(prone).z - anchor.z) < .25f && prone.pelvis.z > anchor.z + .5f,
            "Prone body did not trail the eye anchor");
    float reach[2]{}, lift[2]{};
    input.forward = 1;
    for (int j = 0; j < 2 * rate; ++j) {
        const auto& pose = t.tick(input);
        const auto skin = playerSkinMatrices(pose, body);
        if (injured) require(skin == playerSkinMatrices(pose), "Arm droop moved a crawling hand");
        for (int i = 0; i < 2; ++i) {
            const playerRig::Side side(i);
            const auto wrist = glm::vec3(skin[side.hand] * glm::vec4(side.wrist, 1));
            const auto& leg = pose.legs[i];
            require(!leg.planted && leg.ankle.z > pose.pelvis.z + .5f && leg.knee.y > .035f &&
                    leg.knee.y < .23f && wrist.y > .025f && wrist.y < .19f,
                    "Crawling limb lost ground clearance");
            const float extension = t.player.feet().z - wrist.z - (anchor.z - prone.supports[i].wrist.z);
            reach[i] = std::max(reach[i], extension);
            lift[i] = std::max(lift[i], wrist.y);
            if (extension > .11f)
                require(leg.ankle.z > pose.legs[1-i].ankle.z + .10f, "Crawl reached with the wrong arm");
        }
    }
    for (int i = 0; i < 2; ++i)
        require(reach[i] > .11f && lift[i] > .11f, "Crawl never recovered and extended each arm");
    input.forward = 0;
    for (int j = 0; j < rate; ++j) t.tick(input);
    const auto idle = t.motion.pose();
    for (int j = 0; j < rate; ++j)
        require(glm::distance(t.tick(input).legs[0].ankle, idle.legs[0].ankle) < .001f,
                "Stationary prone player kept crawling");
    input.crouch = false;
    input.toggleProne = true;
    t.tick(input);
    for (int j = 0; j < rate; ++j) t.tick();
    require(t.motion.pose().posture == 0 && crown(t.motion.pose()).y > 1.7f &&
            t.motion.pose().legs[0].planted && t.motion.pose().legs[1].planted,
            "Rising from prone retained crawl targets");
}

void stanceContacts(const CollisionWorld& world, int rate) {
    // Slide diagonally along the front of the wall while leaning toward it.
    // The leg heading is different from the one used by the head and chest.
    Trial wall(world, rate, 4, .45f);
    FPSInput input;
    input.crouch = true;
    input.lean = -1;
    input.yawDegrees = -52;
    input.forward = .55f;
    for (int j = 0; j < rate; ++j) {
        const auto& pose = wall.tick(input);
        if (j < rate / 2) continue;
        const auto& player = wall.player;
        PlayerUpperBody body;
        body.lean = playerLeanTransform(player.eyePosition() - player.leanOffset(),
                                        player.eyeHeight(), input.yawDegrees, player.lean());
        const auto skin = playerSkinMatrices(pose, body);
        const auto head = skin[playerRig::head];
        const auto sight = playerSightPoints(skin);
        const auto neutral = playerSightPoints(playerSkinMatrices(pose));
        require(glm::distance(sight.points[0], neutral.points[0]) > .12f &&
                glm::distance(sight.points[2], neutral.points[2]) < .02f,
                "A crouching lean must expose the rig's head while the pelvis stays behind cover");
        const auto face = glm::vec3(head * glm::vec4(0, 1.68f, .16f, 1));
        require(player.feet().z < .32f && player.lean() < -.7f && face.z > .02f,
                "Diagonal crouch pushed the face through the wall");
    }

    // Join an already prone player partway up the ramp, then cross the yaw seam.
    PlayerLocomotion motion(clips());
    FPSState state;
    state.posture = 2;
    state.grounded = true;
    const auto floor = world.walkingGroundAt(-4, 0, -.1f, 1.f);
    require(floor && floor->normal.z > .18f, "Missing ramp");
    state.feet = {-4, floor->height + .1f, 0};
    state.groundNormal = floor->normal;
    motion.reset(state, world);
    const auto& prone = motion.pose();
    const auto clearance = [&](glm::vec3 p) {
        const auto hit = world.walkingGroundAt(p.x, p.z, -.1f, 1.f);
        require(bool(hit), "Missing surface under prone body");
        return p.y - hit->height;
    };
    const auto sight = playerSightPoints(playerSkinMatrices(prone));
    for (const auto point : sight.points)
        require(clearance(point) > 0 && clearance(point) < .75f,
                "Prone sight points must follow the player down to the ramp");
    for (int i = 0; i < 2; ++i) {
        const auto ankle = clearance(prone.legs[i].ankle);
        const auto wrist = clearance(prone.supports[i].wrist);
        require(ankle > .11f && ankle < .18f && wrist > .03f && wrist < .09f,
                "Prone hands and feet did not follow the ramp independently");
    }
    state.feet = {0, .002f, 12};
    state.groundNormal = {0,1,0};
    state.bodyYawDegrees = 179;
    motion.reset(state, world);
    const auto last = motion.pose().legs[0].ankle;
    state.bodyYawDegrees = -179;
    motion.update(1.f / rate, state, world);
    require(glm::distance(last, motion.pose().legs[0].ankle) < .09f, "Prone turn spun through the yaw seam");
}

void strideSync(const CollisionWorld& world, int rate) {
    Trial t(world, rate, 8, 15);
    int contacts[3][2]{};
    for (int tick = 0; tick < rate * 6; ++tick) {
        const int gait = tick / (2 * rate);
        const auto before = t.motion.pose();
        const auto& p = t.tick({gait == 0 ? .36f : 1.f, 0, -90, gait == 2});
        for (int i = 0; i < 2; ++i) {
            require(glm::distance(elbowDirection(p.gait, i), elbowDirection(before.gait, i)) < 14.f / rate,
                    "Abrupt arm change while accelerating");
            if (tick % (2 * rate) < rate || before.legs[i].planted || !p.legs[i].planted) continue;
            ++contacts[gait][i];
            require(std::abs(std::remainder(p.stridePhase - i * .5f, 1.f)) < .03f,
                    "Motion drifted out of phase with planted feet");
        }
    }
    for (const auto& pair : contacts) require(pair[0] && pair[1], "Missing contact in steady gait");
}

void strafe(const CollisionWorld& world, int rate, float direction, float intensity, bool run) {
    Trial t(world, rate, 0, 14);
    const int lead = direction > 0 ? 1 : 0;
    int contacts[2]{};
    for (int tick = 0; tick < rate * 4; ++tick) {
        const auto before = t.motion.pose();
        const bool reversing = tick >= rate * 2;
        const float side = reversing ? -direction : direction;
        const auto& p = t.tick({0, side * intensity, -90, run});
        if (t.lifts[0] + t.lifts[1] == 1)
            require(t.lifts[lead] == 1, "Strafe started with the inside foot");
        require(p.legs[1].foot.sole.x - p.legs[0].foot.sole.x > .13f, "Strafe crossed the feet");
        if (intensity < .4f)
            require(p.legs[0].planted || p.legs[1].planted, "Both feet lifted during a slow sidestep");
        require(std::abs(p.torsoYaw + 90.f) < .1f && std::abs(p.pelvisYaw + 90.f) < 1.f,
                "Sidestep turned the character away from the view");
        if (tick < rate * 3 / 2 || reversing) continue;
        if (intensity == 1) {
            const auto up = p.gait.hips * p.gait.chest * glm::vec3(0, 1, 0);
            require(-up.x * side > .035f, "Shuffle lacked lateral weight transfer");
        }
        for (int i = 0; i < 2; ++i) {
            if (before.legs[i].planted || !p.legs[i].planted) continue;
            ++contacts[i];
            require(std::abs(std::remainder(p.stridePhase - i * .5f, 1.f)) < .06f,
                    "Strafe lost contact timing");
        }
    }
    require(contacts[0] && contacts[1], "Strafe did not alternate support");
}

void directionalTravel(const CollisionWorld& world, int rate) {
    for (float right : {-1.f, 1.f}) {
        strafe(world, rate, right, .32f, false);
        strafe(world, rate, right, .36f, false);
        strafe(world, rate, right, 1, false);
        strafe(world, rate, right, 1, true);
        for (float forward : {-1.f, 1.f}) {
            Trial diagonal(world, rate, 0, 14);
            for (int i = 0; i < rate * 2; ++i) diagonal.tick({forward, right});
            const auto& pose = diagonal.motion.pose();
            const float twist = (pose.pelvisYaw - pose.torsoYaw) * forward * right;
            require(std::abs(pose.torsoYaw + 90.f) < .1f && twist > 25.f && twist < 46.f,
                    "Diagonal stride did not angle the hips independently of the chest");
        }
    }
    Trial backward(world, rate, 0, 14);
    int contacts[2]{};
    for (int tick = 0; tick < rate * 3; ++tick) {
        const auto before = backward.motion.pose();
        const auto& p = backward.tick({-1});
        if (tick < rate) continue;
        for (int i = 0; i < 2; ++i) {
            if (before.legs[i].planted || !p.legs[i].planted) continue;
            ++contacts[i];
            require(p.legs[i].foot.sole.z > backward.player.feet().z &&
                    elbowDirection(p.gait, i).z > elbowDirection(p.gait, 1 - i).z,
                    "A backward step must put the same-side arm forward");
        }
    }
    require(contacts[0] && contacts[1], "Missing backpedal contacts");
}

void directionReplay(const CollisionWorld& world, int rate) {
    Trial trial(world, rate, 0, 12);
    bool loadSide = false, loadBack = false, loadCut = false;
    float reach = 1, retract = -1;
    glm::vec3 previous[2]{};
    for (int frame = 0; frame < 12 * rate; ++frame) {
        const float time = float(frame) / rate;
        const auto& pose = trial.tick(locomotion::directionReplay(time));
        const auto skin = playerSkinMatrices(pose);
        for (int i = 0; i < 2; ++i) {
            const playerRig::Side arm(i);
            const auto wrist = glm::vec3(skin[arm.hand] * glm::vec4(arm.wrist, 1)) - trial.player.feet();
            if (time > 2.3f && time < 3.05f && i == 0) {
                reach = std::min(reach, wrist.z);
                retract = std::max(retract, wrist.z);
            }
            if ((time > 3.1f && time < 3.6f) || (time > 6.9f && time < 7.35f))
                require(glm::distance(previous[i], wrist) < 5.f / rate, "Wrist snapped through a reversal");
            previous[i] = wrist;
        }
        if (pose.gait.sway.y < -.165f) {
            if (time > 3.1f && time < 3.7f) loadSide = true;
            else if (time > 6.9f && time < 7.4f) loadBack = true;
            else if (time > 8.42f && time < 9.4f) loadCut = true;
            else require(time > 1.65f && time < 2.2f, "Stopping or turning in place triggered a running pivot");
        }
    }
    require(retract - reach > .15f && loadSide && loadBack && loadCut,
            "Directional replay lost counter-swing or a planted change of direction");
}

void curveReplay(const CollisionWorld& world, int rate) {
    Trial trial(world, rate, locomotion::curveSpawn.x, locomotion::curveSpawn.z);
    PlayerLocomotion blended(clips(), PlayerLocomotion::Selection::blended);
    blended.reset(trial.player.movementState(), world);
    float right = 0, left = 0;
    for (int tick = 0; tick < rate * 12; ++tick) {
        const float time = float(tick) / rate;
        const auto before = trial.motion.pose();
        const auto& pose = trial.tick(locomotion::curveReplay(time));
        blended.update(trial.dt, trial.player.movementState(), world);
        const auto& base = blended.pose();
        const auto bank = [](const PlayerGaitPose& gait) {
            return -(gait.hips * gait.chest * glm::vec3(0, 1, 0)).x;
        };
        const float extra = bank(pose.gait) - bank(base.gait);
        if (time > 1.65f && time < 4.f) right += extra * trial.dt;
        if (time > 5.f && time < 7.3f) left += extra * trial.dt;
        for (int i = 0; i < 2; ++i) {
            const auto& a = pose.legs[i];
            const auto& b = base.legs[i];
            require(a.planted == b.planted && (!a.planted || glm::distance(a.foot.sole, b.foot.sole) < .0001f),
                    "Matching changed a planned contact");
            require(glm::distance(elbowDirection(before.gait, i), elbowDirection(pose.gait, i)) < 14.f / rate,
                    "Arm snapped at a motion match");
        }
    }
    require(right > .06f && left < -.06f, "Matched poses failed to bank into both turns");
}

void transitionEntry() {
    const auto stride = clips().sample(2, .15f, 0);
    for (unsigned support : {1u, 2u}) {
        PlayerTransition clip;
        auto gait = stride;
        clips().applyTransition(gait, clip, {.3f, 0}, {.9f, 0}, {support, true}, .06f);
        require(clip.kind == PlayerTransition::Kind::start && clip.mirrored == (support == 2),
                "Start ignored its loaded foot");
        require(glm::distance(gait.sway, stride.sway) > .001f, "Start never shifted weight");
        for (int i = 0; i < 2; ++i)
            require(gait.sides[i].lift == stride.sides[i].lift && gait.sides[i].pitch == stride.sides[i].pitch,
                    "Transition replaced live ankle motion");
    }
    for (float side : {-1.f, 1.f}) {
        PlayerTransition clip;
        auto gait = stride;
        clips().applyTransition(gait, clip, {-3.45f, side * 3.45f}, {-2.8f, side * 2.8f}, {}, .05f);
        require(clip.kind == PlayerTransition::Kind::backDiagonalSprintStop && clip.mirrored == (side < 0),
                "Backward diagonal sprint ended in a forward stop");
    }
}

void transitionReplay(const CollisionWorld& world, int rate, bool diagonal, const std::vector<FPSState>& snapshots = {}) {
    using Kind = PlayerTransition::Kind;
    const auto spawn = diagonal ? locomotion::diagonalSpawn : locomotion::transitionSpawn;
    Trial trial(world, rate, spawn.x, spawn.z);
    std::vector<Kind> sequence;
    Kind last = Kind::none;
    for (int tick = 0; tick < rate * 12; ++tick) {
        const auto before = trial.motion.pose().gait;
        if (snapshots.empty()) {
            const float time = float(tick) / rate;
            trial.tick(diagonal ? locomotion::diagonalReplay(time) : locomotion::transitionReplay(time));
        } else {
            // Present the same movement with only the root available between 20 Hz snapshots.
            const float p = float(tick + 1) * 20 / rate;
            const int k = std::min(int(p), int(snapshots.size()) - 2);
            auto state = snapshots[k];
            state.feet = glm::mix(state.feet, snapshots[k + 1].feet, p - k);
            trial.motion.update(trial.dt, state, world);
        }
        const auto& clip = trial.motion.transition();
        if (clip.kind == Kind::none) last = Kind::none;
        if (clip.weight > .4f && clip.kind != last) {
            sequence.push_back(clip.kind);
            last = clip.kind;
            if (diagonal && clip.kind >= Kind::diagonalStart) {
                const bool left = clip.kind == Kind::backDiagonalStart || clip.kind == Kind::backDiagonalStop ||
                                  clip.kind == Kind::crossCut || clip.kind == Kind::diagonalSprintCut;
                if (clip.kind != Kind::diagonalStop)
                    require(clip.mirrored == left, "Diagonal loaded the wrong side");
            } else if (clip.kind == Kind::cut || clip.kind == Kind::sprintCut)
                require(clip.mirrored == (clip.kind == Kind::sprintCut), "Cut leaned into the wrong turn");
        }
        for (int i = 0; i < 2; ++i)
            require(glm::distance(elbowDirection(before, i), elbowDirection(trial.motion.pose().gait, i)) < 14.f / rate,
                    "Arm snapped during a transition");
    }
    if (diagonal) {
        // A shared entry can be visible until a 45-degree exit is observable.
        sequence.erase(std::remove_if(sequence.begin(), sequence.end(), [](Kind kind) {
            return kind == Kind::cut || kind == Kind::sprintCut;
        }), sequence.end());
        require(sequence == std::vector<Kind>{Kind::diagonalStart, Kind::diagonalStop, Kind::backDiagonalStart,
                    Kind::backDiagonalStop, Kind::start, Kind::diagonalCut, Kind::crossCut, Kind::diagonalStop,
                    Kind::start, Kind::diagonalSprintCut, Kind::sprintCrossCut, Kind::diagonalSprintStop},
                "Missing diagonal launch, brake or directional cut");
    } else require(sequence == std::vector<Kind>{Kind::start, Kind::stop, Kind::sideStart, Kind::sideStop,
                Kind::start, Kind::sprintStop, Kind::start, Kind::cut, Kind::sideStop,
                Kind::start, Kind::sprintCut, Kind::sideStop}, "Missed or repeated a transition");
    require(trial.motion.transition().kind == Kind::none, "Transition persisted at rest");
}

void transitionSnapshots(const CollisionWorld& world, bool diagonal) {
    FPSController player;
    require(player.spawn(diagonal ? locomotion::diagonalSpawn : locomotion::transitionSpawn, world), "Snapshot replay spawn failed");
    std::vector<FPSState> snapshots{player.movementState()};
    for (int tick = 0; tick < 60 * 12; ++tick) {
        const float time = float(tick) / 60;
        player.update(1.f / 60, diagonal ? locomotion::diagonalReplay(time) : locomotion::transitionReplay(time), world);
        if ((tick + 1) % 3 == 0) snapshots.push_back(player.movementState());
    }
    for (int rate : {30, 60, 120, 144}) transitionReplay(world, rate, diagonal, snapshots);
}

void inertialization() {
    PlayerInertialization history;
    const glm::vec3 axis(1, 0, 0);
    auto sample = [&](float angle, float sway, float dt, bool negate = false) {
        PlayerGaitPose gait;
        gait.sides[0].arm = glm::angleAxis(angle, axis);
        if (negate) gait.sides[0].arm = -gait.sides[0].arm;
        gait.sway.x = sway;
        gait.sides[0].lift = .12f;
        gait.sides[1].pitch = -.25f;
        history.apply(gait, dt, true);
        require(gait.sides[0].lift == .12f && gait.sides[1].pitch == -.25f,
                "Inertialization changed ankle motion");
        return gait;
    };
    // Continue across the quaternion hemisphere boundary at constant speed.
    for (int i = 0; i < 6; ++i) {
        const float angle = 3.1f + .01f * i;
        const auto gait = sample(angle, .001f * i, .005f, i % 2);
        require(std::abs(glm::dot(gait.sides[0].arm, glm::angleAxis(angle, axis))) > .999999f,
                "Equivalent quaternion signs interrupted a smooth swing");
    }
    // An abrupt new target in the opposite direction must retain both
    // the previous position and some forward momentum.
    const auto first = sample(2.5f, -.06f, .005f);
    const auto rotated = first.sides[0].arm * glm::vec3(0, 1, 0);
    require(rotated.z < std::sin(3.15f) && first.sway.x > .005f, "Interruption erased outgoing velocity");
    auto previous = first;
    for (int i = 0; i < 4; ++i) previous = sample(2.5f, -.06f, .01f);
    auto last = sample(3.7f, .07f, .005f);
    require(glm::distance(elbowDirection(previous, 0), elbowDirection(last, 0)) < .05f &&
            glm::distance(previous.sway, last.sway) < .006f, "Second interruption stacked a stale correction");
    for (int i = 0; i < 20; ++i) last = sample(3.7f, .07f, i % 2 ? .016f : .005f);
    require(last.sides[0].arm == glm::angleAxis(3.7f, axis) && last.sway.x == .07f,
            "Inertia did not release back to the exact target");
    sample(1, 0, .01f);
    history.reset();
    const auto reset = sample(0, 0, .01f);
    require(reset.sides[0].arm == glm::quat(1,0,0,0) && reset.sway.x == 0, "Reset kept old joint momentum");
}

void interruptions(const CollisionWorld& world, int rate) {
    Trial trial(world, rate, locomotion::interruptionSpawn.x, locomotion::interruptionSpawn.z);
    PlayerLocomotion reference(clips(), PlayerLocomotion::Selection::matchedWithoutInertia);
    reference.reset(trial.player.movementState(), world);
    glm::vec3 previous[2][2]{};
    float peak[2]{};
    for (int tick = 0; tick < rate * 12; ++tick) {
        const float time = float(tick) / rate;
        const auto before = trial.motion.pose().gait;
        const auto raw = reference.pose().gait;
        const auto& pose = trial.tick(locomotion::interruptionReplay(time));
        reference.update(trial.dt, trial.player.movementState(), world);
        const auto& base = reference.pose();
        for (int i = 0; i < 2; ++i) {
            const auto& foot = pose.legs[i];
            const auto& other = base.legs[i];
            require(foot.planted == other.planted && (!foot.planted || foot.foot.sole == other.foot.sole),
                    "Inertialization moved a contact");
            const glm::vec3 velocity[] = {
                (elbowDirection(pose.gait, i) - elbowDirection(before, i)) / trial.dt,
                (elbowDirection(base.gait, i) - elbowDirection(raw, i)) / trial.dt};
            for (int mode = 0; mode < 2; ++mode) {
                peak[mode] = std::max(peak[mode], glm::distance(velocity[mode], previous[mode][i]));
                previous[mode][i] = velocity[mode];
            }
            require(glm::length(velocity[0]) < 14.f, "Inertia overshot a fast arm swing");
            if ((time > 1.35f && time < 1.6f) || time > 11.95f)
                require(glm::distance(elbowDirection(pose.gait, i), elbowDirection(base.gait, i)) < .001f,
                        "Steady travel or idle retained a correction");
        }
    }
    require(peak[0] < .85f * peak[1], "Inertia failed to soften the sharpest arm reversal");
}

void pivot(const CollisionWorld& world, int rate) {
    for (const float angle : {-175.f, -130.f, -85.f, 85.f, 130.f, 175.f}) {
        Trial t(world, rate, 0, 17);
        for (int tick = 0; tick < rate * 3; ++tick) {
            const auto before = t.motion.pose();
            const float yaw = tick < rate ? -90.f : -90.f + angle;
            const auto& p = t.tick({1, 0, yaw, true});
            const float twist = std::remainder(p.torsoYaw - p.pelvisYaw, 360.f);
            const float turn = std::remainder(p.torsoYaw - before.torsoYaw, 360.f);
            require(std::abs(twist) <= 51.f && std::abs(turn) < 450.f / rate, "Sudden chest rotation");
            const auto right = glm::vec3(-std::sin(glm::radians(p.pelvisYaw)), 0,
                                          std::cos(glm::radians(p.pelvisYaw)));
            require(glm::dot(p.legs[1].foot.sole - p.legs[0].foot.sole, right) > .12f &&
                    glm::distance(p.legs[0].knee, p.legs[1].knee) > .11f, "Pivot crossed the legs");
            for (int i = 0; i < 2; ++i)
                require(glm::distance(p.legs[i].foot.sole, before.legs[i].foot.sole) < 20.f / rate,
                        "Foot snapped during a pivot");
        }
        require(std::abs(std::remainder(t.motion.pose().torsoYaw + 90.f - angle, 360.f)) < 1.f,
                "Chest failed to catch up after a pivot");
    }
    // Steer continuously across the yaw wrap in both directions. The mean
    // lean should follow the curve even as the arm swing changes sides.
    for (float direction : {-1.f, 1.f}) {
        Trial t(world, rate, 0, 14);
        float bank = 0;
        for (int tick = 0; tick < rate * 3; ++tick) {
            const float yaw = -90.f + direction * 120.f * tick / rate;
            const auto& p = t.tick({1, 0, yaw});
            require(std::abs(std::remainder(p.torsoYaw - yaw, 360.f)) < 10.f, "Turn went the long way");
            if (tick >= rate) bank -= direction * (p.gait.hips * p.gait.chest * glm::vec3(0, 1, 0)).x;
        }
        require(bank / (2 * rate) > .035f, "Body did not bank into a sustained turn");
    }
}

void turnClips(const CollisionWorld& world, int rate) {
    for (int angle : {-180, -90, -45, 45, 90, 180}) {
        Trial t(world, rate);
        // Stay just inside the yaw seam so both half-turn directions are unambiguous.
        const float target = -90.f + std::clamp(angle, -179, 179);
        const int steps = std::abs(angle) == 180 ? 6 : std::abs(angle) == 90 ? 4 : 2;
        for (int frame = 0; frame < 2 * rate; ++frame) {
            const auto& pose = t.tick({0, 0, target});
            const auto& turn = t.motion.turn();
            if (frame == 0) {
                require(turn.degrees == angle && turn.steps == steps, "Wrong turn clip or mirror");
                require(pose.legs[angle > 0 ? 0 : 1].planted, "Turn opened with the inside foot");
            }
            require(pose.legs[0].planted || pose.legs[1].planted, "Turn lost both supports");
        }
        require(t.lifts[0] == steps / 2 && t.lifts[1] == steps / 2 && !t.motion.turn().step,
                "Turn skipped a step or shuffled after settling");
        for (const auto& leg : t.motion.pose().legs)
            require(leg.planted && std::abs(std::remainder(leg.foot.yawDegrees - target, 360.f)) < 1.f,
                    "Turn did not finish facing the requested direction");
    }

    Trial t(world, rate, 0, 12);
    int spinSteps = 0, departures = 0;
    for (int frame = 0; frame < 12 * rate; ++frame) {
        const float time = float(frame) / rate;
        const auto input = locomotion::turnReplay(time);
        const auto before = t.motion.pose();
        const bool turning = t.motion.turn().step != 0;
        const auto& pose = t.tick(input);
        if (time > 4.9f && time < 8.5f) {
            require(std::abs(std::remainder(input.yawDegrees - pose.pelvisYaw, 360.f)) < 70.f,
                    "Feet fell behind continuous rotation");
            for (int i = 0; i < 2; ++i)
                if (before.legs[i].planted && !pose.legs[i].planted) ++spinSteps;
        }
        if (turning && input.forward > 0 && pose.speed > .1f) {
            require(!t.motion.turn().step, "A turn kept playing after departure");
            departures |= input.run ? 2 : 1;
        }
        for (int i = 0; i < 2; ++i)
            require(glm::distance(elbowDirection(before.gait, i), elbowDirection(pose.gait, i)) < 14.f / rate,
                    "Turn interruption snapped the arms");
    }
    require(spinSteps >= 12 && departures == 3, "Missing continuous steps or walk and sprint departures");
}

void turnAndTap(const CollisionWorld& world, int rate) {
    Trial t(world, rate);
    for (int i = 0; i < rate; ++i) t.tick({0, 0, -70});
    require(t.lifts[0] + t.lifts[1] == 0, "A small look should only turn the torso");
    for (int i = 0; i < rate * 2; ++i) {
        const auto& p = t.tick({0, 0, 0});
        require(p.legs[0].planted || p.legs[1].planted, "Both feet lifted during a turn");
    }
    require(t.lifts[0] >= 2 && t.lifts[1] >= 2 && std::abs(t.motion.pose().pelvisYaw) < 1.f,
            "A quarter turn needs alternating short steps");
    for (int i = 0; i < rate * 2; ++i) t.tick({0, 0, 179});
    const int steps = t.lifts[0] + t.lifts[1];
    for (int i = 0; i < rate; ++i) t.tick({0, 0, -179});
    require(t.lifts[0] + t.lifts[1] == steps, "A two-degree turn across the yaw wrap shuffled the feet");
    Trial tap(world, rate);
    for (int i = 0; i < rate / 10; ++i) tap.tick({1});
    for (int i = 0; i < rate; ++i) tap.tick();
    require(tap.lifts[0] == 1 && tap.lifts[1] == 1, "Tap must step and settle");
    for (const auto& leg : tap.motion.pose().legs)
        require(leg.planted && std::abs(leg.foot.sole.z - tap.player.feet().z) < .026f,
                "Tap left the trailing foot behind");
}

void startAndStop(const CollisionWorld& world, int rate) {
    Trial trial(world, rate, locomotion::stopSpawn.x, locomotion::stopSpawn.z);
    float lastTravel = 0, furthest = locomotion::stopSpawn.z;
    bool transferred = false, tapped = false, braced = false, recovered = false;
    for (int frame = 0; frame < 12 * rate; ++frame) {
        const float time = float(frame) / rate;
        const auto before = trial.motion.pose();
        const auto& pose = trial.tick(locomotion::stopReplay(time));
        const auto root = trial.player.feet();
        const auto& clip = trial.motion.transition();
        if (time < 1.f) require(clip.weight < .35f, "Tap used a full start");
        if (time > 9.f && time < 9.55f)
            require(clip.kind != PlayerTransition::Kind::start, "Braking from a backpedal triggered a start");
        if (pose.speed > .01f) lastTravel = time;
        if (time >= 4.95f && time < 5.2f)
            require(pose.legs[0].planted || pose.legs[1].planted, "Sprint took off before the first step landed");
        for (int i = 0; i < 2; ++i) {
            const auto& leg = pose.legs[i];
            if (time < 1.f) {
                require(leg.foot.sole.y < .055f, "Tap used a full walking arc");
                if (!leg.planted && (pose.pelvis.x - root.x) * (i ? 1.f : -1.f) < -.015f)
                    transferred = true;
                if (!before.legs[i].planted && leg.planted && time < .58f) tapped = true;
            }
            if (time - lastTravel > .26f)
                require(leg.planted && std::abs(leg.foot.sole.z - root.z) < .026f,
                        "Feet kept stepping after the controller stopped");
            if ((time >= 4.f && time < 4.7f) || (time >= 6.3f && time < 7.f)) {
                furthest = std::min(furthest, leg.foot.sole.z);
                if (pose.speed < .01f)
                    require(root.z - furthest < .045f, "Braking stride overshot the stopping point");
            }
        }
        if (time > 6.5f && time < 6.65f) {
            const auto up = pose.gait.hips * pose.gait.chest * glm::vec3(0, 1, 0);
            if (pose.pelvis.y - root.y < .88f && up.z < -.09f) braced = true;
        }
        if (time > 7.f && time < 7.3f && pose.pelvis.y - root.y > .91f) recovered = true;
    }
    require(transferred && tapped, "Tap missed its weight shift or first contact");
    require(braced && recovered, "Sprint stop lost its knee compression or recovery");
}

void lateRelease(const CollisionWorld& world, int rate) {
    // Vary the release across the last part of a slow stride. A nearly
    // planted foot must finish smoothly, even when it is ahead of the stop.
    for (int release = rate * 5 / 4; release <= rate * 7 / 5; ++release) {
        Trial trial(world, rate, 8, 15);
        for (int i = 0; i < release; ++i) trial.tick({.36f});
        for (int i = 0; i < rate / 2; ++i) {
            const auto before = trial.motion.pose();
            const auto& pose = trial.tick();
            for (int leg = 0; leg < 2; ++leg)
                require(pose.legs[leg].foot.sole.z - before.legs[leg].foot.sole.z < 4.f / rate,
                        "Late release snapped the swinging foot backward");
        }
    }
}

void obstacles(const CollisionWorld& world, int rate) {
    Trial wall(world, rate, 4);
    for (int i = 0; i < rate * 2; ++i) wall.tick({1});
    const int steps = wall.lifts[0] + wall.lifts[1];
    const float phase = wall.motion.pose().stridePhase;
    for (int i = 0; i < rate; ++i) wall.tick({1});
    require(wall.player.feet().z > .29f && wall.player.feet().z < .31f &&
            wall.lifts[0] + wall.lifts[1] == steps, "Player kept walking against a wall");
    const auto& stopped = wall.motion.pose();
    require(stopped.stridePhase == phase &&
            glm::distance(elbowDirection(stopped.gait, 0), elbowDirection(clips().sample(0, 0, 3), 0)) < .001f,
            "Blocked controller kept playing a movement clip");

    Trial stairs(world, rate, 0, 1);
    for (float direction : {1.f, -1.f}) {
        bool seen[4]{};
        for (int i = 0; i < rate * 3; ++i) {
            const auto& p = stairs.tick({direction * .32f});
            for (const auto& leg : p.legs) if (leg.planted) {
                const auto& sole = leg.foot.sole;
                const int level = std::clamp(int(std::ceil(-sole.z / .55f)), 0, 3);
                require(std::abs(sole.y - .18f * level) < .002f, "Foot missed a stair surface");
                const auto toe = world.walkingGroundAt(sole.x, sole.z - .19f, -.1f, 1.f);
                require(toe && toe->height <= sole.y + .002f, "Planted toes penetrated a riser");
                seen[level] = true;
            }
        }
        for (bool contact : seen) require(contact, "Skipped a tread at slow speed");
    }
    Trial ramp(world, rate, -4);
    bool tilted = false;
    for (int i = 0; i < rate * 2; ++i)
        for (const auto& leg : ramp.tick({.5f}).legs)
            if (leg.planted && leg.foot.normal.z > .18f) tilted = true;
    require(tilted, "Soles did not follow the ramp");

    Trial descent(world, rate, -4, -3);
    for (int i = 0; i < rate * 2; ++i) {
        const auto before = descent.motion.pose();
        const auto& after = descent.tick({1, 0, -90, true});
        for (int j = 0; j < 2; ++j)
            require(glm::distance(before.legs[j].foot.sole, after.legs[j].foot.sole) < 20.f / rate,
                    "Swing jumped when the landing entered probe range");
    }
}

void stairFlights(const CollisionWorld& world, const CollisionWorld& visible, int rate) {
    const auto& flight = locomotion::stairs().front();
    // At some offsets the closest spot on the tread would put the ankles
    // too close together. A wider plant must remain settled in both directions.
    for (float turn : {-45.f, 45.f}) for (float offset : {.05f, .4f, .8f}) {
        FPSState state{};
        state.grounded = true;
        state.bodyYawDegrees = -90.f;
        const float d = (5 + offset) * flight.depth;
        state.feet = flight.bottom + d * flight.uphill;
        state.feet.y = flight.rampHeight(d) + .06f;
        PlayerLocomotion motion(clips());
        const PlayerGround ground(world, &locomotion::stairs());
        motion.reset(state, ground);
        state.bodyYawDegrees += turn;
        for (int tick = 0; tick < rate * 2; ++tick) {
            motion.update(1.f / rate, state, ground);
            const auto& legs = motion.pose().legs;
            if (tick >= rate)
                require(legs[0].planted && legs[1].planted, "Turn kept shuffling on a narrow step");
        }
    }
    enum Route { replay, walk, sprint, diagonal, turnAround };
    for (auto route : {replay, walk, sprint, diagonal, turnAround}) {
        Trial t(world, rate, locomotion::stairSpawn.x - (route == diagonal ? .56f : 0), locomotion::stairSpawn.z);
        std::vector<bool> up(flight.treads), down(flight.treads);
        float turnTime = -1, highest = 0;
        bool stopped = false, descending = false, split = false;
        const bool slow = route != walk && route != sprint;
        for (int tick = 0; tick < rate * 12; ++tick) {
            const float time = float(tick) / rate;
            auto input = locomotion::stairReplay(time);
            if (route != replay) {
                const float along = flight.along(t.player.feet());
                if (turnTime < 0 && along > (route == turnAround ? 1.6f : flight.run + .55f))
                    turnTime = time + .6f;
                descending = turnTime > 0 && time > turnTime;
                if (descending && along < -.6f) break;
                input = {};
                if (turnTime < 0 || time >= turnTime + .95f) input.forward = slow ? .36f : 1.f;
                input.run = route == sprint;
                input.yawDegrees = (descending ? 90.f : -90.f) + (route == diagonal ? 12.f : 0);
            } else descending = time >= 6.f;
            const auto before = t.motion.pose();
            const auto& pose = t.tick(input);
            const auto root = t.player.feet();
            highest = std::max(highest, root.y);
            require(!pose.airborne && pose.pelvis.y > root.y + .5f, "Stair stride lost balance");
            if (slow) require(pose.legs[0].planted || pose.legs[1].planted, "Walking step lost both supports");
            const float distance = flight.along(root);
            if (distance > .25f && distance < flight.run - .25f)
                require(std::abs(root.y - flight.rampHeight(distance)) < .1f, "Body left the smooth ramp");
            if (route == replay && time > 3.1f && time < 3.3f) {
                require(pose.legs[0].planted && pose.legs[1].planted, "Feet shuffled at rest midway up stairs");
                stopped = true;
            }
            if (pose.legs[0].planted && pose.legs[1].planted &&
                std::abs(pose.legs[0].foot.sole.y - pose.legs[1].foot.sole.y) > .12f) split = true;
            const auto skin = playerSkinMatrices(pose);
            for (int i = 0; i < 2; ++i) {
                const auto& leg = pose.legs[i];
                const auto p = leg.foot.sole;
                require(glm::distance(p, before.legs[i].foot.sole) < (slow ? 10.f : 24.f) / rate,
                        "Foot changed treads abruptly");
                const playerRig::Side side(i);
                for (float end : {-.07f, .20f}) for (float edge : {-.05f, .05f}) {
                    const auto corner = glm::vec3(skin[side.foot] *
                        glm::vec4(side.ankle.x + edge, 0, side.ankle.z + end, 1));
                    const auto ground = visible.walkingGroundAt(corner.x, corner.z, -.01f, 2.5f);
                    require(ground && ground->height <= corner.y + .003f, "Shoe cut through a visible stair");
                }
                if (!leg.planted) continue;
                const auto tread = visible.walkingGroundAt(p.x, p.z, -.01f, 2.5f);
                require(tread && std::abs(tread->height - p.y) < .002f && leg.foot.normal.y > .999f,
                        "Planted foot missed the horizontal tread");
                const int level = int(std::round(p.y / flight.rise));
                if (level > 0 && level <= flight.treads) (descending ? down : up)[level - 1] = true;
            }
        }
        require(highest > (route == turnAround ? 1.f : 2.3f) && t.player.feet().z > .5f,
                "Player did not traverse both directions");
        if (route == replay) {
            require(stopped && split, "Replay missed a stop or weight transfer between treads");
            for (int i = 0; i < flight.treads; ++i)
                require(up[i] && down[i], "Slow player skipped a tread on ascent or descent");
        }
    }
}

void runAndJump(const CollisionWorld& world, int rate) {
    Trial t(world, rate, 8, 10);
    bool flight = false;
    for (int i = 0; i < rate * 2; ++i) {
        const auto& p = t.tick({1, 0, -90, true});
        require(!p.airborne, "A running stride triggered a jump");
        if (!p.legs[0].planted && !p.legs[1].planted) flight = true;
    }
    require(flight && t.motion.pose().speed > 5, "Run lacks a flight phase");
    for (int i = 0; i < rate; ++i) {
        const auto& p = t.tick({0, 0, -90, false, i == 0});
        if (!t.player.grounded()) require(!p.legs[0].planted && !p.legs[1].planted, "Airborne foot lock");
    }
    require(t.player.grounded(), "Player did not land");
}

void vaultPose(const CollisionWorld& world, int rate) {
    Trial trial(world, rate, locomotion::vaultLane, 3.2f);
    int takeoffs = 0, contacts = 0;
    bool vaulting = false;
    for (int i = 0; i < rate * 5; ++i) {
        const float seconds = float(i) / rate;
        FPSInput input;
        input.forward = seconds >= .3f && seconds < 4.7f ? 1.f : 0.f;
        input.jump = (seconds >= 1.32f && seconds < 1.42f) || (seconds >= 2.98f && seconds < 3.08f);
        const auto& pose = trial.tick(input);
        const auto state = trial.player.movementState();
        if (!state.vault) {
            require(pose.vaultSupport == 0, "Vault left hands behind on the ledge");
            if (vaulting) {
                require(state.grounded && state.horizontalVelocity.y < -1, "Vault stopped at touchdown");
                require(contacts > rate / 12, "Vault never established a two-hand plant");
                contacts = 0;
            }
            vaulting = false;
            continue;
        }
        if (!vaulting) ++takeoffs;
        vaulting = true;
        require(pose.airborne && !pose.legs[0].planted && !pose.legs[1].planted,
                "Vault held a stale foot lock");
        if (pose.vaultSupport == 1) {
            ++contacts;
            const auto skin = playerSkinMatrices(pose);
            for (int side : {0, 1}) {
                const playerRig::Side arm(side);
                const auto wrist = glm::vec3(skin[arm.hand] * glm::vec4(arm.wrist, 1));
                const auto expected = state.vault->ledge + glm::vec3(side ? .21f : -.21f, .046f, -.06f);
                require(glm::distance(wrist, expected) < .006f, "Vault wrist slid off the near lip");
            }
        }
        for (const auto& leg : pose.legs) {
            const auto lip = state.vault->ledge;
            if (leg.foot.sole.z < lip.z && leg.foot.sole.z > lip.z - .48f)
                require(leg.foot.sole.y > lip.y, "Vault foot passed through the obstacle");
        }
    }
    require(takeoffs == 2 && !vaulting && trial.player.feet().z < -5.2f,
            "Vault course did not clear both barriers");
}

void ledgePose(const CollisionWorld& world, int rate) {
    using Style = PlayerVault::Style;
    Trial trial(world, rate, locomotion::ledgeSpawn.x, locomotion::ledgeSpawn.z);
    glm::vec3 previous[2]{};
    bool hurdle = false, speed = false, drop = false, pulling = false, standing = false;
    int catches = 0;
    for (int frame = 0; frame < 12 * rate; ++frame) {
        const auto before = trial.player.movementState();
        const auto& pose = trial.tick(locomotion::ledgeReplay(float(frame) / rate));
        const auto state = trial.player.movementState();
        const auto& path = state.vault;
        const auto skin = playerSkinMatrices(pose);
        if (path && path->hanging() && (!before.vault || !before.vault->hanging())) ++catches;
        if (before.vault && before.vault->hanging() && !path)
            drop = !state.grounded && state.verticalVelocity < 0;
        for (int i : {0, 1}) {
            const playerRig::Side arm(i);
            const auto wrist = glm::vec3(skin[arm.hand] * glm::vec4(arm.wrist, 1));
            if ((path && path->climb) || (catches == 1 && !state.grounded))
                require(glm::distance(previous[i], wrist) < 10.f / rate, "Wrist snapped during grab or drop");
            previous[i] = wrist;
            if (!path) continue;
            const auto lip = path->ledge;
            const auto& leg = pose.legs[i];
            if (leg.foot.sole.z < lip.z && (path->climb || leg.foot.sole.z > lip.z - .36f))
                require(leg.foot.sole.y >= lip.y - .002f, "Foot passed through the obstacle");
            if (path->style() == Style::hurdle) {
                require(pose.vaultSupport == 0, "Hurdle planted a hand");
                hurdle = true;
            }
            if (path->style() == Style::speed && pose.vaultSupport == 1) {
                require(pose.supports[i].weight == float(i), "Speed vault needed both hands");
                speed = true;
            }
            if (path->climb) {
                require(wrist.z > lip.z || wrist.y >= lip.y, "Grab crossed the platform face");
                if (path->hanging())
                    require(pose.vaultSupport == 1 && !leg.planted && leg.knee.z > lip.z,
                            "Hang lost hand support or put the knee inside the wall");
                pulling |= path->progress > PlayerVault::hangProgress && pose.vaultSupport == 1;
                standing |= pose.legs[0].planted && pose.legs[1].planted;
            }
            if (pose.vaultSupport * pose.supports[i].weight == 1) {
                const auto target = lip + glm::vec3(i ? .21f : -.21f, .046f, -.06f);
                require(glm::distance(wrist, target) < .005f, "Hand slid off the lip");
            }
        }
    }
    require(hurdle && speed && catches == 2 && drop && pulling && standing &&
            trial.player.grounded() && trial.player.feet().y > 2.09f && trial.player.feet().z < -9,
            "Incomplete ledge replay");
}

void traversalPose(const CollisionWorld& world, int rate, bool lateJump) {
    Trial trial(world, rate, locomotion::climbLane, 4.2f);
    int contacts[2]{};
    bool lead = false, standing = false;
    glm::vec3 previous[2]{};
    for (int frame = 0; frame < 6 * rate; ++frame) {
        const float time = float(frame) / rate;
        auto input = locomotion::traversalReplay(time);
        if (lateJump) input.jump = time >= 3.3f && time < 3.4f;
        const auto& pose = trial.tick(input);
        const auto state = trial.player.movementState();
        const auto skin = playerSkinMatrices(pose);
        for (int i = 0; i < 2; ++i) {
            const playerRig::Side arm(i);
            const auto wrist = glm::vec3(skin[arm.hand] * glm::vec4(arm.wrist, 1));
            if (state.grounded && state.feet.z < -4.7f && state.feet.y < .1f) {
                require(wrist.z > -5.5f && pose.legs[i].foot.sole.z > -5.31f,
                        "Approach stride passed through the platform face");
            }
            if (state.vault && state.vault->climb) {
                if (lateJump) require(state.vault->start.z < -5.1f, "Late climb started too far from the face");
                require(glm::distance(previous[i], wrist) < 10.f / rate, "Climbing wrist flipped during reach");
                const auto lip = state.vault->ledge;
                require(wrist.z > lip.z || wrist.y >= lip.y, "Wrist cut through the platform");
                if (pose.vaultSupport == 1) {
                    const auto target = lip + glm::vec3(i ? .21f : -.21f, .046f, -.06f);
                    require(glm::distance(wrist, target) < .005f, "Climbing hand missed its hold");
                }
                const auto& leg = pose.legs[i];
                if (leg.planted)
                    require(leg.foot.sole.z < lip.z && std::abs(leg.foot.sole.y - lip.y) < .003f,
                            "Climbing foot planted away from the top");
            }
            previous[i] = wrist;
        }
        if (!state.vault) continue;
        if (pose.vaultSupport == 1) ++contacts[state.vault->climb];
        if (state.vault->climb) {
            lead |= pose.legs[0].planted && !pose.legs[1].planted;
            standing |= pose.legs[0].planted && pose.legs[1].planted;
        } else require(!state.jumpHeld, "Running vault used a jump press");
    }
    require(contacts[0] > rate / 12 && contacts[1] > rate / 4 && lead && standing &&
            trial.player.grounded() && trial.player.feet().z < -7 && trial.player.feet().y > 1.44f,
            "Run, vault, climb and walk sequence missed a contact or landing");
}

void jumpPose(const CollisionWorld& world, int rate, bool running) {
    Trial t(world, rate, 8, 15);
    FPSInput input;
    input.forward = running ? 1.f : 0.f;
    input.run = running;
    for (int i = 0; i < rate; ++i) t.tick(input);
    int impact = -1;
    bool tucked = false, compressed = false;
    for (int i = 0; i < rate * 3 / 2; ++i) {
        const auto before = t.motion.pose();
        input.jump = i == 0;
        const auto& p = t.tick(input);
        const auto root = t.player.feet();
        for (int side = 0; side < 2; ++side) {
            require(glm::distance(elbowDirection(before.gait, side), elbowDirection(p.gait, side)) < 14.f / rate,
                    "Arm snapped during jump or recovery");
            require(glm::distance(before.legs[side].foot.sole, p.legs[side].foot.sole) < 20.f / rate,
                    "Foot snapped during jump or recovery");
        }
        if (!t.player.grounded()) {
            require(p.airborne && !p.legs[0].planted && !p.legs[1].planted, "Foot planted during flight");
            if (p.legs[0].foot.sole.y - root.y > .2f && p.legs[1].foot.sole.y - root.y > .15f &&
                elbowDirection(p.gait, 1).y > -.25f) tucked = true;
        } else {
            require(!p.airborne, "Jump continued after landing");
            if (impact < 0) {
                impact = i;
                // This lane is flat at y=0. The capsule retains a 2 mm skin above it.
                for (const auto& leg : p.legs)
                    require(leg.planted && std::abs(leg.foot.sole.y) < .001f,
                            "Missing support at touchdown");
            }
            if (i - impact < rate / 4 && p.pelvis.y - root.y < .8f) compressed = true;
        }
    }
    require(tucked && compressed, "Missing leg tuck or landing compression");
    const auto& pose = t.motion.pose();
    const auto expected = clips().sample(running ? 6.f : 0.f, pose.stridePhase, 2.5);
    require(glm::distance(elbowDirection(expected, 1), elbowDirection(pose.gait, 1)) < .01f,
            "Landing did not release back to the controller's gait");
}

void roofJump(const CollisionWorld& world) {
    FPSState state;
    state.feet = {8, .002f, 4};
    state.grounded = true;
    state.horizontalVelocity = state.vehicleCarry = {0,-25};
    PlayerLocomotion motion(clips());
    motion.reset(state,world);
    const auto foot = motion.pose().legs[0].foot.sole - state.feet;
    for (int frame = 0; frame < 5; ++frame) {
        state.feet.z -= 25.f/30;
        require(motion.update(1.f/30,state,world) && motion.pose().speed < .001f &&
                motion.pose().legs[0].planted && glm::distance(motion.pose().legs[0].foot.sole,state.feet+foot) < .003f,
                "Passive riding at 90 km/h must not animate a sprint");
    }
    state.grounded = false;
    state.verticalVelocity = 2;
    state.feet += glm::vec3(0,2,-25)/30.f;
    require(motion.update(1.f/30,state,world) && motion.pose().airborne,
            "A roof jump at 90 km/h reset the airborne pose at 30 Hz");
    state.feet.x += 8;
    require(!motion.update(1.f/30,state,world), "Airborne momentum hid a teleport");
}

void shortDrop(const CollisionWorld& world, int rate) {
    // Drop from rest above the flat lane, roughly one stair height.
    FPSState state;
    state.feet = {8, .18f, 4};
    PlayerLocomotion motion(clips());
    motion.reset(state, world);
    for (int i = 1; i <= rate; ++i) {
        const float t = float(i) / rate;
        state.feet.y = std::max(.002f, .18f - .5f * 9.81f * t * t);
        state.grounded = state.feet.y == .002f;
        state.verticalVelocity = state.grounded ? 0.f : -9.81f * t;
        motion.update(1.f / rate, state, world);
        require(elbowDirection(motion.pose().gait, 1).y < -.65f, "Short drop raised arms like a high jump");
    }
    require(motion.pose().legs[0].planted && motion.pose().legs[1].planted, "Drop left a foot in the air");
}

void independentPlayers(const CollisionWorld& world) {
    std::vector<PlayerLocomotion> players(8, PlayerLocomotion(clips()));
    FPSState state;
    state.grounded = true;
    for (int frame = 0; frame < 90; ++frame) {
        for (int i = 0; i < 8; ++i) {
            state.feet = {float(i), 0, 9.f - i * frame * .002f};
            players[i].update(1.f / 60, state, world);
        }
    }
    for (int i = 0; i < 8; ++i) {
        const auto& p = players[i].pose();
        require(std::abs(p.pelvis.x - i) < .04f && std::abs(p.speed - i * .12f) < .001f,
                "Shared state across players");
    }
    state.feet = {-10, 0, 8};
    players.back().update(1.f / 60, state, world);
    for (const auto& leg : players.back().pose().legs)
        require(glm::distance(leg.foot.sole, state.feet) < .15f, "Teleport retained stale foot locks");
}
} // namespace

int main() try {
    packagedModel();
    const viewer::CollisionWorld world(locomotion::course());
    const viewer::CollisionWorld visible(locomotion::course(true));
    swimmingPose(world);
    roofJump(world);
    gaitSampling();
    postureSampling();
    directionalSampling();
    motionSearch();
    transitionEntry();
    transitionSnapshots(world, false);
    transitionSnapshots(world, true);
    inertialization();
    for (const int rate : {30, 60, 120}) {
        postures(world, rate);
        postures(world, rate, true);
        stanceContacts(world, rate);
        strideSync(world, rate);
        directionalTravel(world, rate);
        directionReplay(world, rate);
        curveReplay(world, rate);
        transitionReplay(world, rate, false);
        transitionReplay(world, rate, true);
        interruptions(world, rate);
        pivot(world, rate);
        turnClips(world, rate);
        turnAndTap(world, rate);
        startAndStop(world, rate);
        lateRelease(world, rate);
        obstacles(world, rate);
        stairFlights(world, visible, rate);
        runAndJump(world, rate);
        vaultPose(world, rate);
        ledgePose(world, rate);
        traversalPose(world, rate, false);
        traversalPose(world, rate, true);
        jumpPose(world, rate, false);
        jumpPose(world, rate, true);
        shortDrop(world, rate);
    }
    independentPlayers(world);
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
