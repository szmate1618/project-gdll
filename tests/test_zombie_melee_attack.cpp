#include "zombie_melee_attack.hpp"
#include "simulation_clock.hpp"
#include "zombie_layer.hpp"
#include "zombie_animation.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

viewer::AnimatedModel asset(float handHeight = 1) {
    viewer::AnimatedModel result;
    result.skeleton.resize(2);
    result.skeleton[0].name = "bip L Hand"; result.skeleton[1].name = "bip R Hand";
    for (bool right : {false, true}) {
        viewer::BakedAnimationClip clip;
        clip.duration = 1; clip.frameCount = 5; clip.loop = false;
        for (auto point : {glm::vec3(-.4f, handHeight, -.1f), {-.4f, handHeight, 0}, {0, handHeight, 1.1f},
                           {.4f, handHeight, .1f}, {-.4f, handHeight, -.1f}}) {
            if (right) point.x = -point.x;
            clip.boneFrames.push_back(glm::translate(glm::mat4(1), right ? glm::vec3(0) : point));
            clip.boneFrames.push_back(glm::translate(glm::mat4(1), right ? point : glm::vec3(0)));
        }
        (right ? result.attackRightClip : result.attackLeftClip) = clip;
    }
    return result;
}

viewer::Model scene(bool wall = false) {
    viewer::Model result;
    const auto quad = [&](const char* name, std::initializer_list<glm::vec3> points) {
        viewer::Primitive p;
        for (auto point : points) { viewer::Vertex v; v.position = point; p.vertices.push_back(v); }
        p.indices = {0, 1, 2, 0, 2, 3};
        result.draws.push_back({result.primitives.size(), glm::mat4(1), name});
        result.primitives.push_back(p);
    };
    quad("terrain", {{-5, 0, -5}, {-5, 0, 5}, {5, 0, 5}, {5, 0, -5}});
    if (wall) quad("building_test_walls", {{-5, 0, .45f}, {5, 0, .45f}, {5, 3, .45f}, {-5, 3, .45f}});
    return result;
}

void contactAndTiming() {
    const auto model = asset(); const viewer::CollisionWorld world(scene());
    for (float dt : {1.f/120, 1.f/60, .2f}) {
        viewer::ZombieInstance zombie; zombie.phase = .83f;
        zombie.displayedAnimationFrame = .5f;
        viewer::ZombieLunge cycle;
        std::vector<viewer::ZombieAttackHit> hits; std::size_t rays = 0;
        std::vector<viewer::NoiseEvent> noises;
        viewer::ZombiePlayer player{{0, 0, 1}, 1.7f, 1.8f, 7};
        require(viewer::beginZombieMeleeAttack(cycle, zombie, model, player, 0), "Authored attack did not start");
        require(zombie.attackClip == 1, "First attack did not select the left hand");
        require(zombie.displayedAnimationFrame == .5f,
            "Simulation discarded the last displayed pose before rendering its replacement");
        double time = 0;
        while (cycle.phase != viewer::ZombieLunge::Phase::ready) {
            time += dt;
            viewer::stepZombieMeleeAttack(cycle, zombie, model, world, 4, &player, 1, dt, time, hits, rays, &noises);
            if (time < .25) require(hits.empty(), "Windup injured a player");
        }
        require(hits.size() == 1 && hits[0].player == 7 && hits[0].damage == .1f && hits[0].zombie == 4,
            "Swept hand contact must emit exactly one base-damage hit at every timestep");
        const auto impact = hits[0].contact - player.feet;
        require(impact.x < 0 && impact.z < 0 && std::abs(impact.y - 1.f) < .0001f &&
                std::abs(glm::length(glm::vec2(impact.x, impact.z)) - .4f) < .0001f,
                "The hit must carry the first swept hand position, including its side and height");
        require(noises.size() == 1 && noises[0].audience == viewer::NoiseAudience::playersOnly,
            "A hand contact must emit one player-only impact, not noise throughout the animation");
        require(glm::length(glm::vec3(zombie.restRoot[3])) < .00001f && !zombie.walking && !zombie.attackClip,
            "Authored attack moved its physical root or retained a finished clip");
        require(!viewer::beginZombieMeleeAttack(cycle, zombie, model, player, time), "Attack skipped cooldown");
        require(viewer::beginZombieMeleeAttack(cycle, zombie, model, player, time + .6), "Recovered attack could not restart");
        require(zombie.attackClip == 2, "Consecutive attacks did not alternate hands");
        zombie.attackSeconds = 100;
        const auto pose = viewer::sampleZombiePose(model, zombie, 123);
        require(pose.size() == 2,
            "Attack pose sampling failed");
        require(glm::distance(glm::vec3(pose[1][3]), { .4f, 1, -.1f }) < .0001f,
            "Attack animation wrapped or used the random locomotion phase");
    }
}

void missesAndObstacles() {
    const auto model = asset();
    for (int mode : {0, 1, 2, 3}) {
        const viewer::CollisionWorld world(scene(mode == 0));
        viewer::ZombieInstance zombie; viewer::ZombieLunge cycle;
        viewer::ZombiePlayer player{{0, 0, 1}, 1.7f, 1.8f, 7};
        require(viewer::beginZombieMeleeAttack(cycle, zombie, model, player, 0), "Miss fixture did not start");
        if (mode == 1) player.feet.x = 2;
        if (mode == 2) player.feet.y = 3;
        if (mode == 3) zombie.ragdoll = true;
        std::vector<viewer::ZombieAttackHit> hits; std::size_t rays = 0;
        std::vector<viewer::NoiseEvent> noises;
        for (int tick = 1; tick <= 120; ++tick)
            viewer::stepZombieMeleeAttack(cycle, zombie, model, world, 0, &player, 1, 1.f/60, tick/60., hits, rays, &noises);
        require(hits.empty(), "Wall, dodge, separate floor or interrupted attacker still caused injury");
        require(mode == 0 ? noises.size() == 1 : noises.empty(),
            "World contact must sound once; a missed or interrupted swing must stay silent");
    }
}

void onlyFirstContactInjures() {
    const auto model = asset(); const viewer::CollisionWorld world(scene());
    viewer::ZombieInstance zombie; viewer::ZombieLunge cycle;
    viewer::ZombiePlayer players[2] = {{{0, 0, 1}, 1.7f, 1.8f, 7}, {{0, 0, .8f}, 1.7f, 1.8f, 5}};
    viewer::beginZombieMeleeAttack(cycle, zombie, model, players[0], 0);
    std::vector<viewer::ZombieAttackHit> hits; std::size_t rays = 0;
    viewer::stepZombieMeleeAttack(cycle, zombie, model, world, 0, players, 2, 1.f, 1, hits, rays);
    require(hits.size() == 1 && hits[0].player == 5, "Swing did not hit only the first contacted player");
}

void passingDuringSwipe() {
    const auto model = asset();
    const viewer::CollisionWorld world(scene());
    for (bool right : {false, true}) {
        for (float forward : {.2f, 0.f, -.01f}) {
            viewer::ZombieInstance zombie;
            viewer::ZombieLunge cycle;
            cycle.nextRight = right;
            viewer::ZombiePlayer player{{0, 0, 1}, 1.7f, 1.8f, 7};
            require(viewer::beginZombieMeleeAttack(cycle, zombie, model, player, 0), "Swipe did not start");
            // Slide around the planted zombie during windup. All three positions
            // touch the attacking hand as the damage window opens.
            player.feet = {right ? .6f : -.6f, 0, forward};
            std::size_t rays = 0;
            require(!viewer::canZombieAttack(zombie, player, world, rays) && rays == 0,
                    "A player at the side must remain outside the cone for starting an attack");
            std::vector<viewer::ZombieAttackHit> hits;
            viewer::stepZombieMeleeAttack(cycle, zombie, model, world, 0, &player, 1, .3f, .3, hits, rays);
            require(cycle.strikeStopped, "The hand must consume the swing even on a rejected contact");
            if (forward < 0)
                require(hits.empty() && rays == 0, "A player behind the zombie must escape the swipe");
            else
                require(hits.size() == 1 && rays == 1, "A clear hand contact up to 90 degrees must land");
        }
    }
}

void proneTorsoContacts() {
    const viewer::CollisionWorld world(scene());
    for (int mode : {0, 1, 2}) {
        const auto model = asset(mode == 2 ? 1.f : .225f);
        viewer::ZombieInstance zombie;
        viewer::ZombieLunge cycle;
        viewer::ZombiePlayer player{{0, 0, 1.5f}, .35f, .45f, 7};
        player.radius = .225f;
        if (mode != 0) player.collisionBox = viewer::CollisionBox{{0, .225f, 1.2f}, {.3f, .225f, .5f}};
        require(viewer::beginZombieMeleeAttack(cycle, zombie, model, player, 0),
                "Prone contact fixture must start an attack");
        std::vector<viewer::ZombieAttackHit> hits; std::size_t rays = 0;
        viewer::stepZombieMeleeAttack(cycle, zombie, model, world, 0, &player, 1, 1.f, 1, hits, rays);
        if (mode == 1)
            require(hits.size() == 1 && hits.front().player == 7,
                    "A low hand sweep must hit the prone torso behind the eye anchor");
        else
            require(hits.empty(), mode == 0 ?
                    "The same hand sweep must miss a capsule confined to the distant eye anchor" :
                    "A standing-height hand sweep must pass above the low prone box");
    }

    const auto model = asset(.225f);
    viewer::ZombieInstance zombie;
    viewer::ZombieLunge cycle;
    viewer::ZombiePlayer players[2] = {{{0, 0, 1.5f}, .35f, .45f, 5}, {{0, 0, .8f}, .35f, .45f, 7}};
    for (auto& player : players) {
        player.radius = .225f;
        player.collisionBox = viewer::CollisionBox{player.feet + glm::vec3(0, .225f, -.3f), {.3f, .225f, .5f}};
    }
    viewer::beginZombieMeleeAttack(cycle, zombie, model, players[0], 0);
    std::vector<viewer::ZombieAttackHit> hits; std::size_t rays = 0;
    viewer::stepZombieMeleeAttack(cycle, zombie, model, world, 0, players, 2, 1.f, 1, hits, rays);
    require(hits.size() == 1 && hits.front().player == 7,
            "Prone box contacts must preserve first-hit ordering across players");
}

void behaviorCommitmentAndSpacing() {
    auto& clock = viewer::SimulationClock::instance();
    const viewer::CollisionWorld clear(scene()), blocked(scene(true));
    for (bool staggered : {false, true}) {
        for (int retreat : {0, 1, 2}) {
            clock.reset();
            viewer::ZombieLayer layer;
            layer.assets.push_back(asset());
            layer.instances.emplace_back();
            layer.setPerceptionStaggering(staggered);
            viewer::ZombiePlayer player{{0, 0, 1}, 1.7f, 1.8f, 7};
            const auto step = [&](const viewer::CollisionWorld& world) {
                clock.advance(1.0 / 60);
                layer.updateBehavior(1.f / 60, player, world);
            };
            step(clear);
            require(layer.instances[0].attackClip == 1, "Behavior fixture must start its first swing");
            auto& zombie = layer.instances[0];
            const auto root = zombie.restRoot;
            bool struck = false, recovered = false;
            double previous = zombie.attackSeconds;
            std::size_t hits = 0;
            for (int tick = 0; tick < 70; ++tick) {
                // Centimeter retreats stay near the approach threshold; a
                // larger dodge and a closing door must let the swing miss.
                player.feet.z = retreat == 1 ? 2.f : 1.f + .01f * float(tick % 10);
                step(retreat == 2 ? blocked : clear);
                hits += layer.attackHits().size();
                require(zombie.restRoot == root && !zombie.walking,
                    "A committed authored swing must not resume pursuit during windup or recovery");
                if (!zombie.attackClip) { recovered = true; break; }
                require(zombie.attackClip == 1 && zombie.attackSeconds > previous,
                    "Player movement or lost visibility restarted the attack animation");
                previous = zombie.attackSeconds;
                struck |= layer.behaviors.find(0)->lunge.phase == viewer::ZombieLunge::Phase::striking;
            }
            require(struck && recovered, "Every started swing must reach its strike and finish recovery");
            require(hits == (retreat == 0 ? 1u : 0u),
                "Small retreats must permit contact; a large dodge or closed door must prevent damage");
            if (retreat != 0) continue;

            // Hold the buffer throughout cooldown, then start a fresh swing
            // without requiring another centimeter of pursuit.
            bool restarted = false;
            for (int tick = 0; tick < 40; ++tick) {
                player.feet.z = tick % 2 ? 1.01f : 1.19f;
                step(clear);
                require(zombie.restRoot == root && !zombie.walking,
                    "Cooldown spacing must absorb small retreats without walking or stopping again");
                if (zombie.attackClip) { restarted = true; break; }
                require(layer.behaviors.find(0)->state != viewer::ZombieState::attacking,
                    "Cooldown must not claim an attack that never started");
            }
            require(restarted && zombie.attackClip == 2,
                "The next alternating swing must start after cooldown while inside the spacing buffer");
            while (zombie.attackClip) step(clear);
            player.feet.z = 1.3f;
            // Perception remains staggered; allow the next target observation.
            for (int tick = 0; tick < 30 && !zombie.walking; ++tick) step(clear);
            require(zombie.restRoot[3].z > root[3].z && zombie.walking && !zombie.attackClip,
                "Leaving the spacing buffer must resume pursuit during cooldown");
        }
    }
}

void approachDuringCooldown() {
    auto& clock = viewer::SimulationClock::instance();
    clock.reset();
    const viewer::CollisionWorld world(scene());
    viewer::ZombieLayer layer;
    layer.assets.push_back(asset());
    layer.instances.emplace_back();
    layer.setPerceptionStaggering(false);
    viewer::ZombiePlayer player{{0, 0, 2}, 1.7f, 1.8f, 7};
    const auto step = [&] {
        clock.advance(1.0 / 60);
        layer.updateBehavior(1.f / 60, player, world);
    };
    step();
    layer.behaviors.find(0)->lunge.nextAttackSeconds = 2;
    for (int tick = 0; tick < 40; ++tick) {
        step();
        require(!layer.instances[0].attackClip && layer.behaviors.find(0)->state != viewer::ZombieState::attacking,
            "Arriving during cooldown must not publish a nonexistent attack");
    }
    const auto root = layer.instances[0].restRoot;
    require(std::abs(root[3].z - 1.f) < .001f, "Cooldown must still allow approach to one meter");
    player.feet.z += .01f;
    step();
    require(layer.instances[0].restRoot == root && !layer.instances[0].walking,
        "Arriving during cooldown must retain the spacing buffer");
    while (clock.seconds() < 2.1 && !layer.instances[0].attackClip) step();
    require(layer.instances[0].attackClip == 1, "A waiting zombie must attack when cooldown expires");
}

void continuousBackwardWalking() {
    auto& clock = viewer::SimulationClock::instance();
    const viewer::CollisionWorld world(scene());
    for (const int fps : {30, 60, 144}) for (bool multiplayer : {false, true}) {
        clock.reset();
        viewer::ZombieLayer layer;
        auto model = asset();
        model.attackLeftClip->duration = model.attackRightClip->duration = 7.f / 3;
        layer.assets.push_back(std::move(model));
        layer.instances.emplace_back();
        viewer::ZombiePlayer player{{0, 0, 1.1f}, 1.7f, 1.8f, 7};
        player.velocity = {0, 0, 3}; // Match the zombie's running speed.
        bool started = false, struck = false, finished = false;
        double previous = -1;
        for (int tick = 0; tick < 3 * fps; ++tick) {
            player.feet.z += 3.f / float(fps);
            clock.advance(1.0 / fps);
            if (multiplayer) layer.updateBehaviorForPlayers(1.f / float(fps), {player}, world, clock.seconds());
            else layer.updateBehavior(1.f / float(fps), player, world);
            const auto& zombie = layer.instances[0];
            if (started && !zombie.attackClip) { finished = true; break; }
            if (!zombie.attackClip) continue;
            started = true;
            require(zombie.attackSeconds > previous,
                "Continuous retreat must not restart the attack's blend or windup");
            previous = zombie.attackSeconds;
            struck |= layer.behaviors.find(0)->lunge.phase == viewer::ZombieLunge::Phase::striking;
            require(layer.attackHits().empty(), "Continuing out of physical reach must still dodge the swing");
        }
        require(started && struck && finished,
            "A player backing away at matching speed within reach must receive a complete swing");
    }

    for (const int fps : {30, 60, 144}) for (const float gap : {.8f, 1.05f}) {
        clock.reset();
        viewer::ZombieLayer layer;
        layer.assets.push_back(asset());
        layer.instances.emplace_back();
        viewer::ZombiePlayer player{{0, 0, gap}, 1.7f, 1.8f, 7};
        player.velocity = {0, 0, 3};
        auto& behavior = layer.behaviors.create(0, 0, {});
        behavior.state = viewer::ZombieState::chasing;
        behavior.sight = viewer::ZombieSight::full;
        behavior.lunge.nextAttackSeconds = 1000;
        float previousZ = 0;
        for (int tick = 0; tick < fps; ++tick) {
            player.feet.z += 3.f / float(fps);
            clock.advance(1.0 / fps);
            layer.updateBehavior(1.f / float(fps), player, world);
            const auto& zombie = layer.instances[0];
            require(!zombie.attackClip, "Moving pursuit must respect attack cooldown");
            require(zombie.restRoot[3].z >= previousZ,
                "A close retreating player must not make the pursuing zombie step backward");
            previousZ = zombie.restRoot[3].z;
            if (tick < fps / 5) continue;
            require(zombie.walking && layer.behaviors.find(0)->state == viewer::ZombieState::chasing,
                "Matching a retreating player during cooldown must not flash between movement and idle");
            require(player.feet.z - zombie.restRoot[3].z < 1.16f,
                "Staggered sightings must not repeatedly give a matching-speed player extra distance");
        }
    }
}

void pursuitUsesObservedMotion() {
    auto& clock = viewer::SimulationClock::instance();
    clock.reset();
    const viewer::CollisionWorld world(scene());
    viewer::ZombieLayer layer;
    layer.assets.push_back(asset());
    layer.instances.emplace_back();
    auto& behavior = layer.behaviors.create(0, 0, {});
    behavior.state = viewer::ZombieState::chasing;
    behavior.lunge.nextAttackSeconds = 1000;
    viewer::ZombiePlayer player{{0, 0, 1.1f}, 1.7f, 1.8f, 7};
    player.velocity = {0, 0, 3};
    clock.advance(.01);
    layer.updateBehavior(.01f, player, world);

    // Change both direction and height between sight slots. Neither live
    // motion nor the unsampled jump may affect the remembered pursuit path.
    player.feet = {.25f, 3, 1.25f};
    player.velocity = {3, 10, 0};
    clock.advance(.05);
    layer.updateBehavior(.05f, player, world);
    auto feet = glm::vec3(layer.instances[0].restRoot[3]);
    require(layer.behaviorStats().perceptionChecks == 0 && behavior.target == glm::vec3(0, 0, 1.1f) &&
            feet.x == 0 && feet.y == 0 && feet.z > .1f,
        "Pursuit between sightings must use recorded horizontal motion without tracking live movement or jumps");

    behavior.perception.nextSeconds = 1000;
    player.feet = {20, 0, 20};
    clock.advance(1);
    layer.updateBehavior(.2f, player, world);
    feet = glm::vec3(layer.instances[0].restRoot[3]);
    require(std::abs(feet.z - .4f) < .001f && feet.x == 0,
        "Stale motion prediction must stop after 100 ms instead of pursuing an unseen player indefinitely");
}

void authoredAssets(const std::filesystem::path& directory) {
    const viewer::CollisionWorld world(scene());
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (entry.path().extension() != ".glb") continue;
        auto layer = viewer::loadZombieLayer(entry.path(), {glm::mat4(1)});
        auto& zombie = layer.instances[0];
        const auto& model = layer.assets[0];
        require(viewer::hasZombieMeleeAttack(model), "Prepared asset lacks attack clips or hand bones");
        viewer::ZombieLunge cycle;
        viewer::ZombiePlayer player{{0, 0, 1}, 1.7f, 1.8f, 7};
        double now = 0;
        for (int side = 0; side < 2; ++side) {
            require(viewer::beginZombieMeleeAttack(cycle, zombie, model, player, now), "Prepared attack could not start");
            std::vector<viewer::ZombieAttackHit> hits; std::size_t rays = 0;
            while (cycle.phase != viewer::ZombieLunge::Phase::ready) {
                now += 1.0/120;
                viewer::stepZombieMeleeAttack(cycle, zombie, model, world, 0, &player, 1, 1.f/120, now, hits, rays);
            }
            if (hits.size() != 1) throw std::runtime_error("Prepared hand missed at approach range: " + entry.path().string() +
                (side ? " right" : " left"));
            now += .6;
        }
    }
}
}

int main(int argc, char** argv) {
    try {
        contactAndTiming(); missesAndObstacles(); onlyFirstContactInjures(); passingDuringSwipe(); proneTorsoContacts();
        behaviorCommitmentAndSpacing(); approachDuringCooldown();
        continuousBackwardWalking();
        pursuitUsesObservedMotion();
        if (argc > 1) authoredAssets(argv[1]);
        std::cout << "Baked zombie attacks, swept hand contacts and one-hit injuries passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
