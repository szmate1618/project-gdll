#include "zombie_active_attack_fixture.hpp"
#include "zombie_doorway_fixture.hpp"
#include "zombie_chase.hpp"
#include "zombie_door_collision.hpp"
#include "zombie_door_pressure.hpp"
#include "zombie_animation.hpp"
#include "zombie_wound_skinning.hpp"
#include "house_fixture.hpp"
#include "door_layer.hpp"
#include "floorplan_layer.hpp"
#include "house_navigation.hpp"
#include "physics_world.hpp"
#include "physics_impacts.hpp"
#include "physics_scene.hpp"
#include "simulation_clock.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>

namespace {
constexpr float dt = 1.f / 60;
using viewer::ZombieState;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

viewer::AnimatedModel meleeAsset() {
    auto asset = zombie_attack_fixture::humanoid();
    // These cases exercise AI and baked hand traces against a stationary panel.
    // Physical arm/door response has its own shared-simulation coverage.
    asset.ragdollBones.fill(-1);
    return asset;
}

void addZombie(viewer::ZombieLayer& layer, glm::vec3 feet, ZombieState state, glm::vec3 target) {
    viewer::ZombieInstance instance;
    instance.restRoot = glm::rotate(glm::translate(glm::mat4(1), feet), glm::radians(180.f), {0, 1, 0});
    instance.transform = instance.restTransform = instance.restRoot;
    const auto id = layer.instances.size();
    layer.instances.push_back(instance);
    auto& behavior = layer.behaviors.create(id, 0, feet);
    behavior.state = state;
    behavior.target = target;
    layer.rebuildSpatialIndex();
}

struct DoorScene {
    viewer::Model model = viewer::test::doorway();
    std::shared_ptr<viewer::PhysicsWorld> physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors;
    viewer::CollisionWorld world;
    viewer::ZombieLayer zombies;
    viewer::ZombiePlayer player{{0, 0, -.4f}, 1.7f, 1.8f, 7};

    explicit DoorScene(bool haveDoor = true)
        : doors(haveDoor ? viewer::prepareDoorPanels(model) : std::vector<viewer::DoorPanel>{}, physics),
          world(model, {}, &doors) {
        viewer::SimulationClock::instance().reset();
        zombies.assets.push_back(meleeAsset());
        zombies.setPerceptionEnabled(true);
        zombies.setPerceptionStaggering(false);
    }

    void step(bool multiplayer = false) {
        auto& clock = viewer::SimulationClock::instance();
        clock.advance(dt);
        if (multiplayer) zombies.updateBehaviorForPlayers(dt, {player}, world, clock.seconds());
        else zombies.updateBehavior(dt, player, world, clock.seconds());
    }

    void stepAttack(viewer::PhysicsScene& scene, viewer::ZombieDoorCollision& blockers) {
        step(true);
        zombies.prepareAttackPhysics(scene, &doors);
        physics->step(dt, [&](float) { blockers.prepare(doors, zombies, world); },
                      [&](float) { blockers.resolve(zombies, viewer::SimulationClock::instance().seconds()); });
        zombies.synchronizePhysics();
    }
};

void repeatedDoorSwings(ZombieState initial, bool multiplayer) {
    DoorScene scene;
    const glm::vec3 target{0, 0, -4};
    const float start = initial == ZombieState::chasing ? 2.f : .5f;
    addZombie(scene.zombies, {0, 0, start}, initial, target);
    float previousZ = start, plantedZ = 0, nearestHand = 10;
    bool finished = false, recovered = false, playerChanged = false;
    int starts = 0;
    unsigned previousClip = 0, lastStartedClip = 0;
    double previousStart = -100;
    for (int tick = 0; tick < 300; ++tick) {
        scene.step(multiplayer);
        const auto& zombie = scene.zombies.instances[0];
        const auto* behavior = scene.zombies.behaviors.find(0);
        const auto expected = viewer::SimulationClock::instance().seconds() < 3 ? initial : ZombieState::investigating;
        require(behavior && behavior->state == expected && behavior->target == target,
                "Door swings must preserve the destination without refreshing a blind chase");
        require(scene.zombies.attackHits().empty(), "A door swing injured a player through the closed panel");
        const float z = zombie.restRoot[3].z;
        require(std::abs(z - previousZ) <= (initial == ZombieState::chasing ? 3.f : 1.2f) * dt + .0001f,
                "Making room to swing must respect the movement speed limit");
        previousZ = z;
        if (zombie.attackClip) {
            if (!plantedZ) plantedZ = z;
            const auto pose = viewer::sampleZombiePose(scene.zombies.assets[0], zombie, 0);
            for (const int hand : {11, 12})
                nearestHand = std::min(nearestHand, (zombie.transform * pose[hand][3]).z);
        }
        if (plantedZ) require(std::abs(z - plantedZ) < .001f, "Cooldown let the attacker walk into a closed door");
        if (zombie.attackClip && !previousClip) {
            const double now = viewer::SimulationClock::instance().seconds();
            if (starts) {
                require(now - previousStart >= 1 + viewer::zombieAttackCooldownSeconds - 2 * dt,
                        "Repeated door swings skipped their normal cooldown");
                require(zombie.attackClip != lastStartedClip, "Repeated door swings must alternate hands");
            }
            require(zombie.restRoot[2].z < -.9f, "A door swing must face the contacted panel");
            previousStart = now;
            lastStartedClip = zombie.attackClip;
            ++starts;
        }
        recovered |= zombie.attackClip && zombie.attackSeconds > .6;
        finished |= previousClip && !zombie.attackClip;
        previousClip = zombie.attackClip;
        if (multiplayer && !playerChanged && zombie.attackClip &&
            zombie.attackSeconds > .1 && zombie.attackSeconds < .25) {
            scene.player.id = 23;
            playerChanged = true;
        }
    }
    require(starts >= 2 && recovered && finished,
            "A hidden player must not cancel door windup, recovery or subsequent swings");
    require(nearestHand >= .10f && nearestHand < .14f,
            "The authored hand must reach the panel without passing through it");
    require(!multiplayer || playerChanged, "The multiplayer fixture must replace a player during door windup");

    scene.player.feet.z = -5;
    scene.doors.setAngle(0, 1.5707963f);
    for (int tick = 0; tick < 600 && scene.zombies.instances[0].restRoot[3].z > -.8f; ++tick)
        scene.step(multiplayer);
    require(scene.zombies.instances[0].restRoot[3].z < -.8f,
            "Opening the panel must let a door attacker resume movement through the doorway");
}

void glancingContactStillTriggers() {
    DoorScene scene;
    // 30 cm body, 2 cm door half-depth, 2 cm proxy clearance and 2 mm skin.
    const glm::vec3 start{-.15f, 0, .342f};
    addZombie(scene.zombies, start, ZombieState::investigating, {3, 0, -1});
    scene.step();
    const auto& zombie = scene.zombies.instances[0];
    require(zombie.restRoot[3].x > start.x + .01f && zombie.restRoot[3].z > .33f,
            "The glancing fixture must successfully slide sideways along the panel");
    require(zombie.attackClip != 0,
            "The prototype must swing on a door contact even when sliding made progress");
}

void partialOpeningAim() {
    const auto asset = meleeAsset();
    enum class Approach { pushOpen, pushBack, released, pastHinge };
    // Measure the attack contact in meters from the hinge. The ordinary
    // approach crosses the live panel a quarter of the way along its width.
    const auto aim = [&](float width, float degrees, Approach approach = Approach::pushOpen) {
        auto model = viewer::test::doorway(true, width);
        auto panels = viewer::prepareDoorPanels(model);
        require(panels.size() == 1, "The aim fixture needs a single panel");
        panels.front().inward = degrees < 0;
        viewer::DoorLayer doors(std::move(panels), std::make_shared<viewer::PhysicsWorld>());
        viewer::CollisionWorld world(model, {}, &doors);
        if (approach == Approach::released) doors.setRestraint(0, {.01f, true});
        doors.setAngle(0, glm::radians(degrees));
        const auto hinge = doors.panel(0).hinge;
        const auto along = glm::normalize(doors.pointState(0, {}).point - hinge);
        const auto outward = glm::cross(along, glm::vec3(0, 1, 0));
        const auto opening = doors.panel(0).inward ? -outward : outward;
        const auto direction = approach == Approach::pushBack ? -opening : opening;
        const auto crossing = hinge + along * (.25f * width);
        auto feet = crossing - direction * .55f;
        if (approach == Approach::pastHinge) feet = hinge - along * .005f - direction * .40f;
        feet.y = 0;
        viewer::ZombieInstance actor;
        actor.restRoot[3] = glm::vec4(feet, 1);
        viewer::ZombieCrowd crowd;
        crowd.reset(1);
        std::optional<glm::vec3> contact;
        for (int tick = 0; tick < 30 && !contact; ++tick) {
            crowd.beginStep(dt);
            crowd.update(0, glm::vec3(actor.restRoot[3]));
            viewer::approachZombieDoor(actor, asset, crossing + direction, .02f, world, crowd, 0, contact);
        }
        require(contact.has_value(), "Expected an attack on the obstructing panel");
        return glm::dot(*contact - hinge, along);
    };
    for (float angle : {-35.f, 35.f}) {
        require(std::abs(aim(.90f, angle) - .63f) < .005f,
                "A narrow door opening away from the zombie needs a strike toward the latch");
        require(std::abs(aim(.90f, angle, Approach::pushBack) - .225f) < .005f,
                "The opposite approach must retain the nearest face");
        require(std::abs(aim(.90f, angle, Approach::released) - .225f) < .005f,
                "Released panels must still follow the route crossing");
    }
    require(std::abs(aim(.90f, -70.f, Approach::pastHinge) - .63f) < .005f,
            "An oblique crossing must keep its aim when the actor steps just past the hinge");
    require(std::abs(aim(.90f, 14.f) - .225f) < .005f && std::abs(aim(.90f, 16.f) - .63f) < .005f,
            "The aim should move away from the hinge as the door opens past 15 degrees");
    require(std::abs(aim(1.19f, 35.f) - .833f) < .005f &&
            std::abs(aim(1.20f, 35.f) - .30f) < .005f &&
            std::abs(aim(1.25f, 35.f) - .3125f) < .005f,
            "The two-body width and wider doorways must retain ordinary aim");
}

void physicalSwingsPushDoor() {
    auto model = viewer::test::doorway(false, 1.6f);
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), physics);
    viewer::CollisionWorld world(model, {}, &doors);
    viewer::PhysicsScene scene(physics, world, {-30, 0, -30}, {30, 3, 30});
    viewer::ZombieLayer zombies;
    zombies.attachPhysics(physics);
    zombies.assets.push_back(zombie_attack_fixture::humanoid());
    zombies.setPerceptionEnabled(true); zombies.setPerceptionStaggering(false);
    addZombie(zombies, {0, 0, .5f}, ZombieState::investigating, {0, 0, -4});
    viewer::ZombiePlayer player{{0, 0, -5}, 1.7f, 1.8f, 7};
    auto& clock = viewer::SimulationClock::instance(); clock.reset();
    bool physicalAttack = false;
    bool impactNoise = false;
    float maximumAngle = 0;
    for (int tick = 0; tick < 180; ++tick) {
        clock.advance(dt); zombies.updateBehavior(dt, player, world, clock.seconds());
        const auto& zombie = zombies.instances[0];
        physicalAttack |= zombie.attackClip && zombie.activeRagdoll && !zombie.ragdoll;
        zombies.prepareAttackPhysics(scene, &doors);
        physics->step(dt);
        for (const auto& impact : physics->impacts().take())
            impactNoise |= impact.audience == viewer::NoiseAudience::playersOnly;
        zombies.synchronizePhysics();
        maximumAngle = std::max(maximumAngle, std::abs(doors.angle(0)));
    }
    require(physicalAttack, "A door-contact swing must activate the existing living physical attack rig");
    require(maximumAngle > .02f, "A physical door swing failed to transfer force to the shared door body");
    require(impactNoise,"Physical zombie strikes on a door must produce player-only impact noise");
}

void breakIn(const std::filesystem::path& model = {}) {
    DoorScene scene;
    auto& zombies = scene.zombies;
    const glm::vec3 start{0, 0, 2};
    if (model.empty()) {
        zombies.assets[0] = zombie_attack_fixture::humanoid();
        addZombie(zombies, start, ZombieState::chasing, {0, 0, -4});
    } else {
        const auto root = glm::rotate(glm::translate(glm::mat4(1), start), glm::radians(180.f), {0, 1, 0});
        zombies = viewer::loadZombieLayer(model, {root});
        zombies.setPerceptionEnabled(true);
        zombies.setPerceptionStaggering(false);
        zombies.instances[0].chaseNormalization = glm::inverse(root) * zombies.instances[0].restTransform;
        auto& behavior = zombies.behaviors.create(0, 0, start);
        behavior.state = ZombieState::chasing;
        behavior.target = {0, 0, -4};
    }
    zombies.attachPhysics(scene.physics);
    viewer::PhysicsScene physics(scene.physics, scene.world, {-30, 0, -30}, {30, 3, 30});
    viewer::ZombieDoorCollision blockers(scene.physics);
    scene.player.feet.z = -5;
    const auto& zombie = zombies.instances[0];
    bool left = false, right = false;
    for (int tick = 0; tick < 60 * 50 && zombie.restRoot[3].z > -.5f; ++tick) {
        scene.stepAttack(physics, blockers);
        if (scene.doors.restraint(0).broken) continue;
        left |= zombie.activeRagdoll && zombie.attackClip == 1;
        right |= zombie.activeRagdoll && zombie.attackClip == 2;
        require(zombie.restRoot[3].z > .6f, "A planted attacker crowded the closed panel");
        if (model.empty() || !zombie.attackClip) continue;

        // Check the actual skinned surface during every swing against the
        // moving rendered plane, including toes and fingertips beyond joints.
        require(zombie.activeRagdoll, "Prepared door attacks must use the solved rig");
        const auto& asset = zombies.assets[0];
        const auto toDoor = glm::inverse(scene.doors.transform(0)) * zombie.transform;
        const float halfWidth = scene.doors.panel(0).halfExtents.x;
        for (std::size_t p = 0; p < asset.model.primitives.size(); ++p)
            for (std::size_t v = 0; v < asset.model.primitives[p].vertices.size(); ++v) {
                const auto point = viewer::posedWoundVertex(asset, p, v, zombie.ragdollBones);
                const auto local = toDoor * glm::vec4(point, 1);
                if (std::abs(local.x) <= halfWidth && local.z < -.001f)
                    throw std::runtime_error("Mesh crossed the closed panel during a swing: " + model.string());
            }
    }
    require(left && right && scene.doors.restraint(0).broken && zombie.restRoot[3].z < -.5f,
            "Sustained physical swings must release the restraint and allow entry");
}

int breachTicks(int count) {
    DoorScene scene;
    scene.zombies.assets[0] = zombie_attack_fixture::humanoid();
    scene.player.feet.z = -4;
    for (int i = 0; i < count; ++i)
        addZombie(scene.zombies, {0, 0, 2.f + .61f * i}, ZombieState::investigating, scene.player.feet);
    scene.zombies.attachPhysics(scene.physics);
    viewer::PhysicsScene physics(scene.physics, scene.world, {-30, 0, -30}, {30, 3, 30});
    viewer::ZombieDoorCollision blockers(scene.physics);
    bool activeAtBack = false;
    for (int tick = 1; tick <= 50 * 60; ++tick) {
        scene.stepAttack(physics, blockers);
        const auto* back = scene.zombies.behaviors.find(count - 1);
        activeAtBack |= back && back->investigation.activeAt > 3.;
        if (scene.doors.restraint(0).broken) {
            require(activeAtBack, "Physical strikes must keep the attacker and the back of the line interested");
            return tick;
        }
    }
    throw std::runtime_error("Door failed to yield in the single-file pursuit fixture");
}

void walkingAloneCannotBreach() {
    // A walker can stop against the panel without pushing the collision
    // margin through it, even after its nearby proxy has gone to sleep.
    for (const float start : {.5f, 1.2f}) {
        DoorScene scene;
        scene.zombies.attachPhysics(scene.physics);
        scene.zombies.assets[0].attackLeftClip.reset();
        scene.zombies.assets[0].attackRightClip.reset();
        scene.player.feet.z = -5;
        addZombie(scene.zombies, {0, 0, start}, ZombieState::chasing, {0, 0, -4});
        viewer::ZombieDoorCollision blockers(scene.physics);
        scene.doors.activateNear({0, 0, 0});
        const auto initial = scene.doors.restraint(0).maxFlexMeters;
        for (int tick = 0; tick < 40 * 60; ++tick) {
            // Keep the walker pressing for the full load test. A stale
            // investigation would now back away from the test panel.
            scene.zombies.behaviors.find(0)->targetObservedSeconds = viewer::SimulationClock::instance().seconds();
            scene.step();
            scene.physics->step(dt, [&](float) { blockers.prepare(scene.doors, scene.zombies, scene.world); });
            require(!scene.zombies.instances[0].attackClip,
                    "The walking-pressure fixture must not gain help from melee attacks");
        }
        const auto z = scene.zombies.instances[0].restRoot[3].z;
        require(z > .33f && z < .35f, "The walker must actually reach the panel");
        require(!scene.doors.restraint(0).broken && scene.doors.restraint(0).maxFlexMeters == initial,
                "A lone walker without a strike must not stretch the door restraint");
    }
}

void missedSwingsExpire() {
    DoorScene scene;
    scene.player.feet.z = -5;
    addZombie(scene.zombies, {0, 0, 2}, ZombieState::investigating, {0, 0, -4});
    // This asset plays its attack but has no physical arm contacts.
    int swings = 0;
    bool attacking = false;
    for (int tick = 0; tick < 60 * 60; ++tick) {
        scene.step();
        const auto& actor = scene.zombies.instances[0];
        if (actor.attackClip && !attacking) ++swings;
        attacking = actor.attackClip != 0;
        require(actor.restRoot[3].z > .3f, "Recovery crossed a closed panel");
        if (scene.zombies.behaviors.find(0)->state == ZombieState::idle) break;
    }
    require(swings >= 2 && !attacking && scene.zombies.behaviors.find(0)->state == ZombieState::idle,
            "Repeated swing starts without physical contact must eventually stop");
}

// Measure the actual first-step deflection of a fresh panel. Use a fixed
// front contact so animation timing cannot obscure the followers' effect.
enum class Interruption { none, gap, wall, retreat, stagger, stop };
float queueDeflection(int followers, Interruption interruption = Interruption::none) {
    DoorScene scene;
    viewer::ZombieCrowd crowd;
    viewer::ZombieDoorPressure pressure;
    crowd.reset(followers + 1);
    for (int i = 0; i <= followers; ++i) {
        const glm::vec3 feet(0, 0, .5f + .601f * i);
        addZombie(scene.zombies, feet, ZombieState::investigating, {0, 0, -4});
        crowd.update(i, feet);
    }
    const auto apply = [&] {
        pressure.contact(0, 0, scene.doors.panel(0).center);
        pressure.apply(scene.doors, scene.zombies, crowd, scene.world);
    };
    apply(); // Cache the local roster before anyone pushes.
    for (int i = 1; i <= followers; ++i) {
        auto feet = glm::vec3(scene.zombies.instances[i].restRoot[3]);
        feet.z += i == 1 && interruption == Interruption::retreat ? .02f : -.02f;
        crowd.constrain(i, feet);
    }
    // Break an existing chain between neighborhood queries.
    if (interruption == Interruption::gap) scene.zombies.instances[1].restRoot[3].z += .05f;
    if (interruption == Interruption::wall) {
        viewer::test::quad(scene.model, "building_partition_walls",
                           {-1, 0, .8f}, {1, 0, .8f}, {1, 2, .8f}, {-1, 2, .8f});
        scene.world = viewer::CollisionWorld(scene.model, {}, &scene.doors);
    }
    if (interruption == Interruption::stagger) scene.zombies.instances[1].activeRagdoll = true;
    if (interruption == Interruption::stop) crowd.beginStep();
    scene.physics->step(dt, [&](float) { apply(); });
    return -scene.doors.angle(0);
}

void localPressure() {
    const float one = queueDeflection(1), two = queueDeflection(2), three = queueDeflection(3);
    require(queueDeflection(0) == 0 && one > 0 && two > one && three > two,
            "Each connected pushing row should add force behind a planted attacker");
    require(three - two < two - one && queueDeflection(4) == three,
            "Pressure must taper with depth and stop after the third following row");
    for (auto interruption : {Interruption::gap, Interruption::wall, Interruption::retreat,
                              Interruption::stagger, Interruption::stop})
        require(queueDeflection(3, interruption) == 0,
                "A gap, wall, retreat, stagger or stop must cut off rear pressure immediately");
}

void onlyDoorContactsTrigger() {
    for (const auto state : {ZombieState::idle, ZombieState::hiding, ZombieState::midnight}) {
        DoorScene scene;
        addZombie(scene.zombies, {0, 0, .31f}, state, {0, 0, -4});
        for (int tick = 0; tick < 120; ++tick) {
            scene.step();
            require(!scene.zombies.instances[0].attackClip,
                    "An idle, hidden or midnight zombie must not start a door attack");
        }
    }
    {
        DoorScene scene;
        addZombie(scene.zombies, {-.3f, 0, .5f}, ZombieState::investigating, {.4f, 0, .5f});
        for (int tick = 0; tick < 60; ++tick) {
            scene.step();
            require(!scene.zombies.instances[0].attackClip, "Passing alongside a door started a swing");
        }
        require(scene.zombies.instances[0].restRoot[3].x > .39f, "Arm clearance blocked a parallel route");
    }
    {
        DoorScene scene(false);
        addZombie(scene.zombies, {0, 0, .5f}, ZombieState::investigating, {0, 0, -4});
        for (int tick = 0; tick < 180; ++tick) {
            scene.step();
            require(!scene.zombies.instances[0].attackClip, "A generic wall contact started a door attack");
        }
        require(scene.zombies.instances[0].restRoot[3].z > 0,
                "The wall fixture must actually obstruct the attempted movement");
    }
    {
        DoorScene scene;
        addZombie(scene.zombies, {0, 0, .95f}, ZombieState::investigating, {0, 0, -4});
        addZombie(scene.zombies, {0, 0, .31f}, ZombieState::idle, {});
        for (int tick = 0; tick < 120; ++tick) {
            scene.step();
            require(!scene.zombies.instances[0].attackClip,
                    "Waiting behind another zombie without touching a panel started a door attack");
        }
    }
}

void houseRouteSurvivesDoorSwing() {
    auto model = house_fixture::house();
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::DoorLayer doors(viewer::prepareDoorPanels(model), physics);
    viewer::CollisionWorld world(model, {}, &doors);
    viewer::FloorplanLayer floors(model, doors, world);
    doors.setAngle(1, .7f);
    floors.update({{0, 1.7f, 8}});
    const auto& plan = floors.resident().begin()->second;
    const auto* graph = floors.navigationGraph(plan.name);
    glm::vec3 from{0}, goal{0};
    bool selected = false;
    for (const auto& source : graph->nodes()) {
        if (source.kind != viewer::HouseNavigationGraph::Kind::RoomCenter || source.storey != 0) continue;
        for (const auto& destination : graph->nodes()) {
            if (destination.kind != viewer::HouseNavigationGraph::Kind::RoomCenter || destination.storey != 0 ||
                source.point == destination.point) continue;
            const auto route = graph->route(source.point, destination.point);
            for (const auto& waypoint : route.points) if (waypoint.door) {
                from = source.point; goal = destination.point; selected = true; break;
            }
            if (selected) break;
        }
        if (selected) break;
    }
    require(selected, "The house fixture must offer an investigation route through an interior door");
    for (std::size_t id = 0; id < doors.count(); ++id) if (doors.present(id)) doors.setAngle(id, 0);

    viewer::ZombieLayer zombies;
    zombies.assets.push_back(meleeAsset());
    zombies.setPerceptionEnabled(true); zombies.setPerceptionStaggering(false);
    zombies.setHouseNavigation(&floors);
    const auto sound = goal + glm::vec3(0, 1.65f, 0);
    addZombie(zombies, from, ZombieState::investigating, sound);
    viewer::ZombiePlayer player{{300, 0, 300}}; player.house = plan.name;
    auto& clock = viewer::SimulationClock::instance(); clock.reset();
    bool recovered = false, finished = false;
    unsigned previousClip = 0;
    for (int tick = 0; tick < 2400 && !finished; ++tick) {
        clock.advance(dt); zombies.updateBehavior(dt, player, world, clock.seconds());
        const auto* behavior = zombies.behaviors.find(0);
        require(behavior && behavior->state == ZombieState::houseInvestigating && behavior->target == sound,
                "Door attacks must preserve the house investigation route and heard room target");
        const auto& zombie = zombies.instances[0];
        recovered |= zombie.attackClip && zombie.attackSeconds > .6;
        finished |= previousClip && !zombie.attackClip;
        previousClip = zombie.attackClip;
    }
    require(recovered && finished, "The house investigator did not complete a door swing");

    for (std::size_t id = 0; id < doors.count(); ++id) if (doors.present(id))
        doors.setAngle(id, doors.panel(id).inward ? -1.5707963f : 1.5707963f);
    for (int tick = 0; tick < 6000 && zombies.behaviors.contains(0); ++tick) {
        clock.advance(dt); zombies.updateBehavior(dt, player, world, clock.seconds());
    }
    require(glm::distance(glm::vec3(zombies.instances[0].restRoot[3]), goal) < .3f,
            "After a door opens, house investigation must complete its original room route");
}
} // namespace

int main(int argc, char** argv) {
    try {
        repeatedDoorSwings(ZombieState::chasing, false);
        repeatedDoorSwings(ZombieState::investigating, false);
        repeatedDoorSwings(ZombieState::investigating, true);
        glancingContactStillTriggers();
        partialOpeningAim();
        physicalSwingsPushDoor();
        breakIn();
        if (argc > 1) {
            int checked = 0;
            for (const auto& entry : std::filesystem::directory_iterator(argv[1])) {
                if (entry.path().extension() != ".glb") continue;
                breakIn(entry.path());
                ++checked;
            }
            require(checked > 0, "No prepared zombie models found");
            std::cout << "Checked all door swings on " << checked << " prepared models\n";
        }
        walkingAloneCannotBreach();
        missedSwingsExpire();
        localPressure();
        const auto solo = breachTicks(1), packed = breachTicks(8);
        require(packed > 4 * 60 && packed + 60 < solo,
                "A packed approach should accelerate a breach while leaving time to respond");
        onlyDoorContactsTrigger();
        houseRouteSurvivesDoorSwing();
        std::cout << "Zombie door-contact attacks, cooldowns, player shielding and investigation resumption passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
