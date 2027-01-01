#include "simulation_clock.hpp"
#include "zombie_doorway_fixture.hpp"
#include "zombie_layer.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void panel(Model& model, float left, float right, float height = 2.f, const char* name = "fences_wood") {
    test::quad(model, name, {left, 0, 0}, {right, 0, 0}, {right, height, 0}, {left, height, 0});
}

Model yard() {
    Model model;
    test::quad(model, "terrain", {-100,0,-100}, {-100,0,100}, {100,0,100}, {100,0,-100});
    return model;
}

struct Encounter {
    CollisionWorld world;
    ZombieLayer zombies;
    ZombiePlayer player{{0, 0, -85}}; // Out of sight, within activation range.

    explicit Encounter(const Model& model) : world(model) {
        SimulationClock::instance().reset();
        zombies.assets.emplace_back();
    }

    void add(glm::vec3 start = {0, 0, -1}, glm::vec3 target = {0, 0, 7}) {
        const auto id = zombies.instances.size();
        auto& actor = zombies.instances.emplace_back();
        actor.transform = actor.restTransform = actor.restRoot = glm::translate(glm::mat4(1), start);
        auto& behavior = zombies.behaviors.create(id, 0, start);
        behavior.state = ZombieState::investigating;
        behavior.target = target;
    }

    glm::vec3 feet(std::size_t id = 0) const { return glm::vec3(zombies.instances.at(id).restRoot[3]); }
    const ZombieBehavior& behavior(std::size_t id = 0) const {
        const auto* b = zombies.behaviors.find(id);
        require(b != nullptr, "Expected an active listener");
        return *b;
    }
    void advance(int ticks) {
        auto& clock = SimulationClock::instance();
        for (int i = 0; i < ticks; ++i) {
            clock.advance(1. / 60);
            zombies.updateBehavior(1.f / 60, player, world, clock.seconds());
        }
    }
};

void gate() {
    auto model = yard();
    panel(model, -3, 3);
    panel(model, -90, -4.1f);
    panel(model, 4.1f, 90);
    Encounter game(model);
    game.add();
    const auto goal = game.behavior().target;
    game.advance(90);
    require(std::abs(game.feet().x) < .01f && game.feet().z < -.29f,
            "A brief obstruction should leave the direct approach alone");
    bool crossed = false;
    for (int i = 0; i < 15 * 60; ++i) {
        const auto previous = game.feet();
        game.advance(1);
        const auto feet = game.feet();
        require(game.behavior().target == goal, "A local waypoint must not replace the original evidence");
        if (previous.z < 0 && feet.z >= 0) {
            require(std::abs(feet.x) >= 3.29f && std::abs(feet.x) <= 3.81f, "Cross inside a body-wide gap");
            crossed = true;
        }
        if (game.behavior().state == ZombieState::idle) break;
    }
    require(crossed && glm::distance(game.feet(), goal) < .02f && game.behavior().state == ZombieState::idle,
            "Walk around the panel, through a gate, then resume the remembered approach");
}

void impassableGap() {
    auto model = yard();
    panel(model, -90, 3);
    panel(model, 3.5f, 90); // The sight ray fits, a 60 cm body does not.
    Encounter game(model);
    game.add();
    bool approached = false;
    for (int i = 0; i < 50 * 60; ++i) {
        game.advance(1);
        approached |= game.feet().x > 2.8f;
        require(game.feet().z < 0, "A gap narrower than the body must not admit a crossing");
        if (game.behavior().state == ZombieState::idle) break;
    }
    require(approached && game.behavior().state == ZombieState::idle && game.feet().z < -2,
            "A failed opening should lead to withdrawal, not endless retries");
}

void crowdedFence() {
    auto model = yard();
    panel(model, -90, 90);
    Encounter game(model);
    for (int row = 0; row < 3; ++row)
        for (int col = -2; col <= 2; ++col)
            game.add({col * .61f, 0, -.31f - row * .61f});
    game.advance(10 * 60);
    int left = 0, right = 0;
    for (std::size_t i = 0; i < game.zombies.instances.size(); ++i) {
        const auto point = game.feet(i);
        require(point.z < -.29f, "Congestion must not push bodies through a fence");
        left += point.x < -2;
        right += point.x > 2;
    }
    require(left >= 3 && right >= 3, "Both ends of a jam should spread down the fence");
    game.advance(35 * 60);
    for (const auto& b : game.zombies.behaviors.entries())
        require(b.state == ZombieState::idle && !b.fence.active(), "Sealed fence should exhaust stale searches");
    game.advance(1);
    game.zombies.makeNoise({0, 0, -6}, 110);
    for (const auto& actor : game.zombies.instances)
        require(actor.heardNoiseRevision == 1, "Disengaged investigators should listen again");
}

void freshEvidence() {
    auto model = yard();
    panel(model, -90, 90);
    Encounter game(model);
    game.add();
    game.advance(5 * 60);
    require(game.behavior().fence.active(), "Fixture should be following the fence");
    game.zombies.makeNoise(game.feet() + glm::vec3(0, 0, -4), 110);
    require(!game.behavior().fence.active() && game.zombies.instances[0].heardNoiseRevision == 1,
            "A fresh audible source can interrupt an unsuccessful investigation");
    game.player.feet = game.feet() + glm::vec3(0, 0, -8);
    game.advance(120);
    require(game.behavior().state == ZombieState::chasing && game.behavior().target == game.player.feet,
            "Fresh visual evidence takes priority over an old fence and a noise");
}

void reacquireOnNearSide() {
    auto model = yard();
    panel(model, -90, 90);
    Encounter game(model);
    game.add();
    game.advance(5 * 60);
    require(game.behavior().fence.active(), "Fixture should be following the fence");
    const glm::vec3 forward(game.zombies.instances[0].restRoot[2]);
    game.player.feet = game.feet() + forward * 5.f;
    game.advance(30);
    require(game.behavior().state == ZombieState::chasing && !game.behavior().fence.active() &&
            glm::distance(game.feet(), game.player.feet) < 4.5f, "A player on this side takes priority immediately");
}

void visiblePlayer() {
    auto model = yard();
    panel(model, -95, 95, 1.f);
    Encounter game(model);
    game.add();
    game.player.feet = {0, 0, 5};
    game.advance(60);
    require(game.behavior().state == ZombieState::chasing, "Low fence should allow recognition");
    bool left = false, right = false;
    for (int i = 0; i < 45; ++i) {
        game.advance(60);
        require(game.behavior().state == ZombieState::chasing && game.feet().z < -.29f,
                "A visible player should keep pursuit alive beyond search timeout");
        left |= game.feet().x < -3;
        right |= game.feet().x > 3;
    }
    require(left && right && game.zombies.instances[0].chaseRevision == 1,
            "A pursuer should try both sides without running out of sight");
}

void unrelatedWall() {
    auto model = yard();
    panel(model, -90, 90, 3.f, "building_test_walls");
    panel(model, -90, 90);
    model.draws.back().transform = glm::translate(glm::mat4(1), {0, 0, 2});
    Encounter game(model);
    game.add();
    game.advance(6 * 60);
    require(!game.behavior().fence.active() && std::abs(game.feet().x) < .01f,
            "A fence beyond a solid building wall cannot start a detour");
}
} // namespace

int main() {
    try {
        gate();
        impassableGap();
        crowdedFence();
        freshEvidence();
        reacquireOnNearSide();
        visiblePlayer();
        unrelatedWall();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
