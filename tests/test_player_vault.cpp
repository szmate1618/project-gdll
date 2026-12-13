#include "box_layer.hpp"
#include "collision_world.hpp"
#include "fps_controller.hpp"
#include "interior_fixture.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
using interior_fixture::quad;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

CollisionWorld barrier(float height = .8f, float depth = .36f, float width = 1.f,
                       float groundEnd = -4.f, float ceiling = 0) {
    Model model;
    model.materials.emplace_back();
    quad(model, {-4,0,groundEnd}, {-4,0,4}, {4,0,4}, {4,0,groundEnd}, "terrain");
    quad(model, {-width,0,0}, {width,0,0}, {width,height,0}, {-width,height,0}, "front");
    quad(model, {width,0,-depth}, {-width,0,-depth}, {-width,height,-depth}, {width,height,-depth}, "back");
    quad(model, {-width,height,-depth}, {-width,height,0}, {width,height,0}, {width,height,-depth}, "top");
    if (ceiling) quad(model, {-1,ceiling,-1}, {1,ceiling,-1}, {1,ceiling,1}, {-1,ceiling,1}, "ceiling");
    interior_fixture::bounds(model);
    return CollisionWorld(model);
}

FPSController start(const CollisionWorld& world, float z = .6f) {
    FPSController player;
    require(player.spawn({0,1.7f,z}, world), "Vault fixture spawn failed");
    return player;
}

FPSInput jump() {
    FPSInput input;
    input.forward = 1;
    input.jump = true;
    return input;
}

void crossing(int rate, float z) {
    const auto world = barrier();
    auto player = start(world, z);
    FPSController restored;
    const auto dt = 1.f / rate;
    int landings = 0;
    bool saved = false;
    float progress = 0, highest = 0;
    for (int i = 0; i < rate * 3 / 2; ++i) {
        auto input = jump();
        if (i > 0) {
            input.yawDegrees = 33;
            input.forward = 0;
        }
        const auto before = player.eyePosition();
        player.update(dt, input, world);
        const auto state = player.movementState();
        for (const auto& event : player.noises()) if (event.kind == NoiseEvent::Kind::landing) {
            ++landings;
            require(glm::distance(event.position, glm::vec3(0,.002f,-.94f)) < .001f,
                    "Vault missed the selected landing");
        }
        require(glm::distance(before, player.eyePosition()) < 6.f * dt + .001f, "Vault teleported the camera");
        highest = std::max(highest, player.eyePosition().y);
        for (const auto& contact : world.contacts(player.feet(), player.bodyRadius(), player.bodyHeight()))
            require(contact.depth < .0002f, "Vault clipped the barrier");
        if (saved) {
            restored.update(dt, input, world);
            require(glm::distance(player.feet(), restored.feet()) < .0001f &&
                    restored.grounded() == player.grounded(), "Vault diverged after restoring movement");
        }
        if (state.vault) {
            require(!player.grounded() && state.vault->progress > progress && state.bodyYawDegrees == -90,
                    "Vault stalled, steered with the view or retained a floor lock");
            progress = state.vault->progress;
            if (!saved && progress > .41f) {
                restored.restoreMovement(state);
                saved = true;
            }
        }
    }
    require(saved && progress > .94f && player.grounded() && landings == 1, "Missing vault or repeated landing");
    // After touchdown the new view yaw changes the axes used by normal braking.
    require(glm::distance(player.feet(), glm::vec3(0,.002f,-.94f)) < .08f &&
            glm::length(player.movementState().horizontalVelocity) < .001f &&
            player.stance() == PlayerStance::Standing, "Vault failed to brake or remained tucked");
    require(highest > 1.9f && highest < 2.2f, "Camera did not follow the tucked body");
}

void reject(const CollisionWorld& world, FPSInput input = jump(), float z = .6f) {
    auto player = start(world, z);
    player.update(.02f, input, world);
    require(!player.movementState().vault && player.verticalVelocity() > 3, "Unsafe vault replaced a jump");
}

void blockedDuringFlight() {
    auto world = barrier();
    auto player = start(world);
    player.update(.32f, jump(), world);
    require(bool(player.movementState().vault), "No vault before obstruction");
    BoxLayer boxes(std::make_shared<PhysicsWorld>());
    boxes.add({0,1.4f,-.79f}, {1,2.7f,.12f});
    world.setBoxes(&boxes);
    player.update(.6f, {}, world);
    require(!player.movementState().vault && player.feet().z > -.45f, "Vault went through a new blocker");
    world.setBoxes(nullptr);
}
} // namespace

int main() try {
    for (int rate : {30, 60, 120}) for (float z : {.302f, .6f, .84f}) crossing(rate, z);
    reject(barrier(.24f)); // Ordinary step.
    reject(barrier(1.05f));
    reject(barrier(.8f, .85f));
    reject(barrier(.8f, .36f, .15f)); // Insufficient hand support.
    reject(barrier(.8f, .36f, 1, -.99f)); // Centre lands, toes overhang.
    reject(barrier(.8f, .36f, 1, -4.f, 1.95f));
    reject(barrier(), jump(), 1.f);
    auto input = jump();
    input.forward = 0;
    reject(barrier(), input);
    input = jump();
    input.crouch = true;
    reject(barrier(), input);
    auto world = barrier();
    auto player = start(world);
    input = jump(); input.jump = false;
    player.update(.5f, input, world);
    require(player.grounded() && player.feet().z > .29f, "Walking triggered a vault without a jump");
    player.update(.2f, jump(), world);
    require(bool(player.movementState().vault), "Vault failed when pressed against a wall");
    player.teleport({2,0,2});
    require(!player.movementState().vault, "Teleport retained the vault path");
    player = start(world);
    player.setEquipmentMassKg(200);
    player.update(.02f, jump(), world);
    require(!player.movementState().vault, "Vault bypassed the equipment penalty");
    blockedDuringFlight();
    std::cout << "Low vault clearance, replay and interruption passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
