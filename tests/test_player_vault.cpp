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
            require(event.decibels == runningFootstepDecibels, "A controlled vault should land at running-step volume");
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

FPSInput sprint() {
    FPSInput input;
    input.run = true;
    input.forward = 1;
    return input;
}

void airborneBarrier(int rate) {
    for (float height : {.45f,.92f}) {
        const auto world = barrier(height);
        auto player = start(world,3.8f);
        const float dt = 1.f/rate;
        for (int i=0;i<rate && player.feet().z>2.45f;++i) player.update(dt,sprint(),world);
        auto input = sprint();
        input.jump = true;
        player.update(dt,input,world);
        require(!player.grounded() && !player.movementState().vault,"Expected ordinary takeoff");
        bool caught = false;
        for (int i=0;i<2*rate && !player.grounded();++i) {
            player.update(dt,sprint(),world);
            if (const auto path = player.movementState().vault) caught |= path->caught;
        }
        require(caught == (height>.7f),"Jump should only convert when the barrier blocks flight");
        require(player.grounded() && player.feet().z<-.5f,"Running jump failed to clear barrier");
    }
}

void automatic(int rate) {
    const auto world = barrier();
    auto player = start(world, 3.2f);
    FPSController restored;
    bool saved = false, crossed = false;
    int landings = 0;
    const float dt = 1.f / rate;
    for (int i = 0; i < rate * 2; ++i) {
        player.update(dt, sprint(), world);
        const auto state = player.movementState();
        if (saved) {
            restored.update(dt, sprint(), world);
            require(restored.feet() == player.feet(), "Replaying an approach changed automatic takeoff");
        } else if (state.vaultRunUp > .4f) {
            restored.restoreMovement(state);
            saved = true;
        }
        if (state.vault) {
            require(!state.vault->climb && state.vaultRunUp == 0 && !state.jumpHeld,
                    "Automatic vault generated a jump press or retained its run-up");
            crossed = true;
        }
        for (const auto& event : player.noises()) if (event.kind == NoiseEvent::Kind::landing) ++landings;
    }
    require(saved && crossed && player.grounded() && player.feet().z < -1.5f && landings == 1,
            "Running approach did not cross the barrier in stride");

    player = start(world, 3.2f);
    for (int i = 0; i < rate && player.feet().z > 1.15f; ++i) player.update(dt, sprint(), world);
    require(player.feet().z > .85f && player.movementState().vaultRunUp == 1, "Missing run-up before braking");
    auto walk = sprint();
    walk.run = false;
    player.update(.5f, walk, world);
    player.update(.8f, sprint(), world);
    require(player.grounded() && player.feet().z > .29f && player.movementState().vaultRunUp == 0,
            "Releasing run or pushing against cover triggered a vault");
}

void noAutomatic(const CollisionWorld& world, float z = 3.2f) {
    auto player = start(world, z);
    for (int i = 0; i < 120; ++i) {
        player.update(1.f / 60, sprint(), world);
        require(player.grounded() && !player.movementState().vault && player.feet().z > .29f,
                "Failed automatic attempt jumped or passed through cover");
    }
}

void climb(int rate, float height, float z) {
    const auto world = barrier(height, 2.f);
    auto player = start(world, z);
    FPSController restored;
    float progress = 0;
    const float dt = 1.f / rate;
    int landings = 0;
    bool saved = false;
    for (int i = 0; i < rate * 2; ++i) {
        auto input = i == 0 ? jump() : FPSInput{};
        if (i > 0) input.yawDegrees = 60;
        const auto eye = player.eyePosition();
        player.update(dt, input, world);
        const auto state = player.movementState();
        require(glm::distance(eye, player.eyePosition()) < 6.f * dt, "Climb camera snapped");
        for (const auto& contact : world.contacts(player.feet(), player.bodyRadius(), player.bodyHeight()))
            require(contact.depth < .0002f, "Climb clipped the platform");
        if (saved) {
            restored.update(dt, input, world);
            require(restored.feet() == player.feet(), "Platform climb diverged after restoring movement");
        }
        if (state.vault) {
            require(state.vault->climb && state.vault->progress > progress && state.bodyYawDegrees == -90,
                    "Climb stalled or turned with the view");
            progress = state.vault->progress;
            if (!saved && progress > .35f) {
                restored.restoreMovement(state);
                saved = true;
            }
        }
        for (const auto& event : player.noises()) if (event.kind == NoiseEvent::Kind::landing) ++landings;
    }
    require(saved && progress > .94f && player.grounded() && landings == 1 &&
            player.feet().z < -.4f && player.feet().z > -1.f && std::abs(player.feet().y - height) < .005f &&
            player.stance() == PlayerStance::Standing && glm::length(player.movementState().horizontalVelocity) == 0,
            "Climb did not finish standing on the platform");
}

FPSInput grab() {
    auto input = jump();
    input.run = true;
    return input;
}

void ledge(int rate, float height, float z) {
    auto world = barrier(height, 2.f);
    auto player = start(world, z);
    const float dt = 1.f / rate;
    for (int i = 0; i < rate; ++i) player.update(dt, grab(), world);
    const auto checkpoint = player.movementState();
    require(checkpoint.vault && checkpoint.vault->hanging() && !checkpoint.grounded &&
            checkpoint.verticalVelocity == 0 && checkpoint.horizontalVelocity == glm::vec2{} &&
            checkpoint.feet.z > .30f && std::abs(checkpoint.feet.y - (height - 1.50f)) < .001f,
            "Held takeoff did not settle into a stationary hang");
    player.update(.8f, {}, world);
    require(player.feet() == checkpoint.feet && player.noises().empty(), "Idle hang drifted or emitted a landing");

    BoxLayer boxes(std::make_shared<PhysicsWorld>());
    boxes.add({0,height + .55f,-.5f}, {1,1,.4f});
    world.setBoxes(&boxes);
    player.update(.1f, jump(), world);
    require(player.movementState().vault && player.movementState().vault->hanging(),
            "Pull-up allowed through a new blocker");
    world.setBoxes(nullptr);
    player.update(.1f, {}, world);
    FPSController resumed;
    resumed.restoreMovement(player.movementState());
    int landings = 0;
    for (int i = 0; i < 2 * rate; ++i) {
        FPSInput input;
        input.jump = i == 0;
        const auto eye = player.eyePosition();
        player.update(dt, input, world);
        resumed.update(dt, input, world);
        require(resumed.feet() == player.feet() && glm::distance(eye, player.eyePosition()) < 6.f * dt,
                "Pull-up jumped or diverged after restoring hang");
        for (const auto& contact : world.contacts(player.feet(), player.bodyRadius(), player.bodyHeight()))
            require(contact.depth < .0002f, "Pull-up clipped the lip");
        for (const auto& event : player.noises()) if (event.kind == NoiseEvent::Kind::landing) ++landings;
    }
    require(player.grounded() && landings == 1 && player.feet().z < -.5f &&
            std::abs(player.feet().y - height) < .005f, "Pull-up missed top or emitted duplicate landings");
    for (bool crouch : {false, true}) {
        player.restoreMovement(checkpoint);
        FPSInput drop;
        drop.crouch = crouch;
        drop.forward = crouch ? 0 : -1;
        player.update(dt, drop, world);
        require(!player.movementState().vault && player.verticalVelocity() < 0, "Drop kept hand support");
        player.update(.8f, {}, world);
        require(player.grounded() && player.feet().y < .01f && player.feet().z > .30f, "Drop missed lower floor");
    }
}

void blockedDuringFlight(bool climb) {
    auto world = climb ? barrier(1.4f, 2.f) : barrier();
    auto player = start(world);
    player.update(.32f, jump(), world);
    const auto path = player.movementState().vault;
    require(path && path->climb == climb, "No traversal before obstruction");
    BoxLayer boxes(std::make_shared<PhysicsWorld>());
    boxes.add({0,1.4f,climb ? -.35f : -.79f}, {1,2.7f,.12f});
    world.setBoxes(&boxes);
    player.update(.9f, {}, world);
    require(!player.movementState().vault && player.feet().z > (climb ? 0.f : -.45f),
            "Traversal went through a new blocker");
    world.setBoxes(nullptr);
}
} // namespace

int main() try {
    for (int rate : {30, 60, 120}) {
        automatic(rate);
        airborneBarrier(rate);
        for (float z : {.302f, .6f, .84f}) {
            crossing(rate, z);
            for (float height : {1.6f, 2.10f, 2.25f}) ledge(rate, height, z);
            for (float height : {.76f, 1.2f, 1.55f}) climb(rate, height, z);
        }
    }
    noAutomatic(barrier(), .82f); // Too little room to build a run-up.
    noAutomatic(barrier(1.25f, 2.f)); // Climbing requires pressing jump.
    noAutomatic(barrier(.8f, .36f, 1, -.99f));
    noAutomatic(barrier(.8f, .36f, 1, -4.f, 1.95f));
    reject(barrier(1.65f, 2.f)); // A higher ledge needs an explicit running jump.
    reject(barrier(2.28f, 2.f), grab());
    reject(barrier(2.05f, .5f), grab());
    reject(barrier(2.05f, 2.f, 1, -4.f, 3.65f), grab());
    noAutomatic(barrier(2.05f, 2.f));
    reject(barrier(1.25f, .8f)); // Too shallow for a standing landing.
    reject(barrier(1.25f, 2.f, 1, -4.f, 2.85f)); // No standing headroom.
    reject(barrier(1.25f, 2.f, .2f)); // Missing lateral support.
    reject(barrier(.24f)); // Ordinary step.
    reject(barrier(1.56f));
    reject(barrier(.8f, .85f));
    reject(barrier(.8f, .36f, .15f)); // Insufficient hand support.
    reject(barrier(.8f, .36f, 1, -.99f)); // Centre lands, toes overhang.
    reject(barrier(.8f, .36f, 1, -4.f, 1.95f));
    reject(barrier(), jump(), 1.21f);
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
    const auto high = barrier(1.5f, 2.f);
    player = start(high);
    player.setEquipmentMassKg(100);
    player.update(.02f, jump(), high);
    require(!player.movementState().vault && player.verticalVelocity() > 0, "Climb bypassed the jump height penalty");
    player = start(high);
    player.setEquipmentMassKg(100);
    player.update(.02f, grab(), high);
    require(!player.movementState().vault, "Grab bypassed the low climb equipment penalty");
    const auto tall = barrier(2.18f, 2.f);
    player = start(tall);
    player.setEquipmentMassKg(100);
    player.update(.02f, grab(), tall);
    require(!player.movementState().vault, "Grab bypassed jump reach");
    blockedDuringFlight(false);
    blockedDuringFlight(true);
    std::cout << "Running vaults, platform climbs, replay and interruption passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
