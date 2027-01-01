#include "box_layer.hpp"
#include "physics_world.hpp"
#include "simulation_clock.hpp"
#include "zombie_doorway_fixture.hpp"
#include "zombie_layer.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Encounter {
    ZombieLayer zombies;
    ZombiePlayer observer{{0, 0, -85}};
    CollisionWorld world;

    explicit Encounter(const Model& model) : world(model) {
        SimulationClock::instance().reset();
        zombies.assets.emplace_back();
    }

    void add(glm::vec3 feet, glm::vec3 goal) {
        const auto id = zombies.instances.size();
        auto& actor = zombies.instances.emplace_back();
        actor.transform = actor.restTransform = actor.restRoot = glm::translate(glm::mat4(1), feet);
        auto& b = zombies.behaviors.create(id, 0, feet);
        b.state = ZombieState::investigating;
        b.target = goal;
    }

    glm::vec3 feet(std::size_t id) const { return glm::vec3(zombies.instances.at(id).restRoot[3]); }
    void tick() {
        auto& clock = SimulationClock::instance();
        clock.advance(1. / 60);
        zombies.updateBehavior(1.f / 60, observer, world);
    }
};

Model yard() {
    Model model;
    test::quad(model, "terrain", {-100,0,-100}, {-100,0,100}, {100,0,100}, {100,0,-100});
    return model;
}

void occupiedGoal() {
    Encounter game(yard());
    // Four investigators want the space occupied by a fifth, who needs
    // to leave. Simply making the surrounding actors idle traps the fifth.
    const glm::vec3 goal(9, 0, 9);
    game.add({}, goal);
    for (float side : {-.601f, .601f}) {
        game.add({side, 0, 0}, {});
        game.add({0, 0, side}, {});
    }
    for (int tick = 0; tick < 60 * 60; ++tick) {
        game.tick();
        if (const auto* b = game.zombies.behaviors.find(0); b && b->state != ZombieState::idle)
            require(b->target == goal, "A local escape must preserve the evidence");
        if (tick == 120) require(glm::length(game.feet(0)) < .05f, "The fixture failed to trap the center");
    }
    require(glm::distance(game.feet(0), goal) < .01f, "An occupied goal must clear space to leave");
    for (const auto& b : game.zombies.behaviors.entries())
        require(b.state == ZombieState::idle, "A ring of neighbours cannot renew its own interest");
}

enum class Interruption { none, sound, sight };

void obstruction(Interruption interruption) {
    auto model = yard();
    test::quad(model, "building_test_walls", {-20,0,0}, {20,0,0}, {20,3,0}, {-20,3,0});
    Encounter game(model);
    game.add({0,0,-1}, {0,0,9});
    bool withdrew = false;
    for (int tick = 0; tick < 60 * 60; ++tick) {
        game.tick();
        const auto p = game.feet(0);
        require(p.z < -.29f, "A local escape crossed a wall");
        if (tick == 60) require(p.z > -.4f, "The investigator must first reach the obstruction");
        if (tick > 60 && p.z < -1.f) withdrew = true;
        if (interruption == Interruption::sound && tick == 270) {
            game.zombies.makeNoise({4,0,-1}, 110);
            require(game.zombies.instances[0].heardNoiseRevision == 1, "A stuck investigator ignored a fresh sound");
            return;
        }
        if (interruption == Interruption::sight && withdrew) {
            game.observer.feet = p - glm::vec3(0,0,5);
            // Check the chase before the zombie reaches melee range.
            for (int i = 0; i < 60; ++i) game.tick();
            const auto* b = game.zombies.behaviors.find(0);
            require(b && b->state == ZombieState::chasing && b->target == game.observer.feet &&
                    game.feet(0).z < p.z - 2.f,
                    "Seeing the player during withdrawal must take precedence");
            return;
        }
    }
    require(interruption == Interruption::none, "The fixture failed to interrupt a recovery");
    const auto* b = game.zombies.behaviors.find(0);
    require(withdrew && (!b || b->state == ZombieState::idle),
            "Backing away and returning to the same wall cannot renew an investigation indefinitely");
}

void propClearsDuringRecovery() {
    auto physics = std::make_shared<PhysicsWorld>();
    BoxLayer boxes(physics);
    boxes.add({0,.5f,0}, {1,1,1});
    Encounter game(yard());
    game.world.setBoxes(&boxes);
    const glm::vec3 goal(0,0,4);
    game.add({0,0,-2}, goal);
    bool blocked = false, moved = false;
    for (int tick = 0; tick < 45 * 60; ++tick) {
        game.tick();
        if (moved) continue;
        const auto z = game.feet(0).z;
        require(z < -.79f && boxes.velocity(0) == glm::vec3(0), "Recovery pushed through a live prop");
        blocked |= z > -.85f;
        if (blocked && z < -1.5f) {
            boxes.setPose(0, {6,.5f,0}, {1,0,0,0});
            moved = true;
        }
    }
    require(moved && glm::distance(game.feet(0), goal) < .02f,
            "The original route must resume when the obstruction clears");
}

void sustainedContact() {
    ZombieCrowd crowd;
    ZombieBehaviorPool pool;
    crowd.reset(5);
    // The highest ID leads, so a contact chain needs several steps to
    // transmit the original time. The last body is on another floor.
    const glm::vec3 positions[] = {{0,0,1.803f}, {0,0,1.202f}, {0,0,.601f}, {}, {0,3,0}};
    for (std::size_t id = 0; id < 5; ++id) {
        crowd.update(id, positions[id]);
        pool.create(id, 0, positions[id]).state = ZombieState::investigating;
    }
    for (int tick = 0; tick <= 260 * 10; ++tick) {
        const double now = tick / 10.;
        crowd.beginStep(.1f);
        if (tick % 25 == 0) pool.find(3)->investigation.struck(now);
        for (std::size_t id = 0; id < 5; ++id) {
            if (id < 3) crowd.constrain(id, positions[id] - glm::vec3(0,0,.1f));
            trackInvestigation(*pool.find(id), positions[id], now, crowd, pool);
        }
        if (tick == 1800) {
            require(!pool.find(0)->investigation.stalled(now), "A slow breach lost the last follower");
            require(pool.find(4)->investigation.stalled(now), "Activity leaked through a floor");
        }
    }
    for (std::size_t id = 0; id < 4; ++id)
        require(pool.find(id)->investigation.stalled(260), "Endless impacts kept the queue active without travel");

    // Oscillation large enough to look like individual steps still cannot
    // restart the allowance. Moving out of the jam should restore it.
    auto& leader = *pool.find(3);
    for (int i = 0; i <= 260; ++i) {
        const auto feet = glm::vec3(i % 2 ? 11.6f : 10.f, 0, 0);
        crowd.update(3, feet);
        trackInvestigation(leader, feet, 261. + i, crowd, pool);
    }
    require(leader.investigation.stalled(521), "Shuffling in place renewed the stationary allowance");
    crowd.update(3, {16,0,0});
    trackInvestigation(leader, {16,0,0}, 522, crowd, pool);
    require(!leader.investigation.stalled(522), "A new obstruction needs a fresh allowance");
}
} // namespace

int main() {
    try {
        occupiedGoal();
        obstruction(Interruption::none);
        obstruction(Interruption::sound);
        obstruction(Interruption::sight);
        propClearsDuringRecovery();
        sustainedContact();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
