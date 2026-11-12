#include "fps_controller.hpp"
#include "camera_rig.hpp"
#include "collision_world.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void near(float actual, float expected, const char* message, float tolerance = .0001f) {
    require(std::abs(actual - expected) < tolerance, message);
}
viewer::Model floor() {
    viewer::Model model;
    viewer::Primitive primitive;
    for (const glm::vec3 point : {glm::vec3(-100, 0, -100), {-100, 0, 100},
                                 {100, 0, 100}, {100, 0, -100}}) {
        viewer::Vertex vertex; vertex.position = point; primitive.vertices.push_back(vertex);
    }
    primitive.indices = {0, 1, 2, 0, 2, 3};
    model.primitives.push_back(primitive);
    model.draws.push_back({0, glm::mat4(1), "terrain"});
    return model;
}
viewer::FPSController spawn(const viewer::CollisionWorld& world, float upper, float lower) {
    viewer::FPSConfig config;
    config.exertion.strainRecoveryPerDay = 0;
    viewer::FPSController player(config);
    require(player.spawn({0, 1.7f, 0}, world), "Muscle mass fixture must spawn");
    viewer::PlayerAttributes attributes;
    attributes.setUpperBodyMuscleMass(upper); attributes.setLowerBodyMuscleMass(lower);
    player.setMovementAttributes(attributes);
    return player;
}
void movement(const viewer::CollisionWorld& world) {
    struct Case { float mass, speed; };
    for (const Case test : {Case{.5f, .875f}, {.75f, .9375f}, {1, 1}, {1.5f, 1.125f}, {2, 1.25f}}) {
        auto player = spawn(world, 1, test.mass), baseline = spawn(world, 1, 1);
        for (const auto direction : {glm::vec2(1, 0), {-1, 0}, {0, 1}, {1, 1}}) {
            near(player.movementSpeed(true, direction.x, direction.y),
                 baseline.movementSpeed(true, direction.x, direction.y) * test.speed,
                 "Every directional running cap must scale with lower muscle mass");
        }
        for (const auto stance : {viewer::PlayerStance::Standing, viewer::PlayerStance::Crouched, viewer::PlayerStance::Prone}) {
            auto state = player.movementState(); state.stance = stance; player.restoreMovement(state);
            const float speed = stance == viewer::PlayerStance::Standing ? 3 : stance == viewer::PlayerStance::Crouched ? 1.5f : .75f;
            near(player.movementSpeed(), speed * test.speed, "Walking and low stance caps must scale with muscle mass");
        }
        player = spawn(world, 1, test.mass);
        viewer::FPSInput input; input.yawDegrees = 0; input.forward = 1; input.run = true;
        player.update(player.config().fixedDt, input, world);
        near(player.movementState().horizontalVelocity.x, .08f * test.mass,
             "Starting acceleration must be proportional to muscle mass");
        for (const float direction : {0.f, -1.f}) {
            auto state = player.movementState(); state.horizontalVelocity = {3, 0}; player.restoreMovement(state);
            input.forward = direction;
            player.update(player.config().fixedDt, input, world);
            near(3 - player.movementState().horizontalVelocity.x, .16f * test.mass,
                 "Stopping and reversal deceleration must be proportional to muscle mass");
        }
        auto state = player.movementState(); state.horizontalVelocity = {6, 0}; player.restoreMovement(state);
        input.forward = 1; input.swingMovementScale = .1f;
        player.update(player.config().fixedDt, input, world);
        near(6 - player.movementState().horizontalVelocity.x, .16f * test.mass,
             "Swing braking must also scale with muscle mass");
    }
}
void jumping(const viewer::CollisionWorld& world) {
    struct Case { float mass, height; };
    for (const Case test : {Case{.5f, .75f}, {.75f, .875f}, {1, 1}, {1.5f, 1.25f}, {2, 1.5f}}) {
        auto player = spawn(world, 1, test.mass);
        viewer::FPSInput input; input.jump = true;
        float apex = player.feet().y;
        for (int i = 0; i < 180; ++i) {
            player.update(player.config().fixedDt, input, world);
            apex = std::max(apex, player.feet().y);
        }
        // Independent ballistic height expectation, allowing fixed-step integration error.
        near(apex, .735984f * test.height, "Muscle mass must scale actual jump height, rather than launch speed", .025f);
        require(player.grounded(), "Holding jump must still land without jumping again");
    }
}
void stamina(const viewer::CollisionWorld& world) {
    struct Case { float upper, lower, capacity; };
    for (const Case test : {Case{.5f, 1, 1.25f}, {1, .5f, 1.25f}, {.5f, .5f, 1.5f},
                           {1, 1, 1}, {2, 1, .75f}, {1, 2, .75f}, {2, 2, .5f}, {.5f, 2, 1}}) {
        for (const float strain : {0.f, 1.f}) {
            for (int mode = 0; mode < 4; ++mode) {
                auto player = spawn(world, test.upper, test.lower);
                auto state = player.movementState(); state.exertion.stamina = 0; state.exertion.strain = strain;
                player.restoreMovement(state);
                for (int i = 0; i < 600; ++i) {
                    if (mode == 0) player.update(1, {}, world);
                    else if (mode == 1) player.restSeated(1);
                    else if (mode == 2) player.restSleeping(1);
                    else player.standGuard(1);
                }
                const float expected = test.capacity * (strain == 0 ? 1 : .8f);
                near(player.exertion().stamina, expected, "Every recovery path must stop at muscle/strain capacity");
                near(player.maximumStamina(), expected, "The controller must report the attribute-adjusted capacity");
                viewer::FPSController restored; restored.restoreMovement(player.movementState());
                near(restored.maximumStamina(), expected, "Checkpoints must retain muscle mass and capacity above one");
            }
        }
    }
    auto player = spawn(world, .5f, .5f);
    auto state = player.movementState(); state.exertion.stamina = 1.5f; player.restoreMovement(state);
    viewer::PlayerAttributes heavy; heavy.setUpperBodyMuscleMass(2); heavy.setLowerBodyMuscleMass(2);
    player.setMovementAttributes(heavy);
    near(player.exertion().stamina, .5f, "Increasing mass must immediately cap stamina");
    player.setMovementAttributes({});
    near(player.exertion().stamina, .5f, "Changing attributes must not refill spent stamina");
    state = player.movementState(); state.exertion.stamina = 1.01f;
    bool rejected = false;
    try { player.restoreMovement(state); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "Checkpoint validation must enforce the actual muscle mass capacity");

    viewer::CameraRig rig(world, {-100, 0, -100}, {100, 1, 100}, 1);
    rig.setMovementAttributes(heavy);
    require(rig.enterWalking(glm::vec3(0, 1.7f, 0)), "Camera fixture must enter walking");
    rig.enterFreeFly();
    require(rig.enterWalking(glm::vec3(0, 1.7f, 0)), "Camera fixture must reenter walking");
    near(rig.player().movementSpeed(true), 7.5f, "Camera mode changes must retain muscle mass");

    for (int mode = 0; mode < 4; ++mode) {
        auto custom = spawn(world, .5f, 1);
        auto configured = custom.movementState();
        configured.attributes.setStamina(2); configured.attributes.setStaminaRegeneration(.02f);
        configured.exertion.stamina = .5f; configured.exertion.strain = 1;
        custom.restoreMovement(configured);
        for (int tick = 0; tick < 120; ++tick) {
            if (mode == 0) custom.update(1.f / 120, {}, world);
            else if (mode == 1) custom.restSeated(1.f / 120);
            else if (mode == 2) custom.restSleeping(1.f / 120);
            else custom.standGuard(1.f / 120);
        }
        const float recovery = mode == 1 ? .02f : mode == 2 ? .04f : .01f;
        near(custom.exertion().stamina, .5f + recovery,
             "All recovery paths must use the player's base regeneration before posture and strain");
        near(custom.maximumStamina(), 1.8f, "Strain must modify recalculated base stamina");
        near(custom.movementState().attributes.baseStats().stamina, 2.25f,
             "Strain and current stamina must never change base stats");
    }
}
}
int main() {
    try {
        const auto model = floor(); const viewer::CollisionWorld world(model);
        movement(world); jumping(world); stamina(world);
        std::cout << "Player muscle mass movement and stamina passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
