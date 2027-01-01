#include "loadout_ids.hpp"
#include "fps_controller.hpp"
#include "collision_world.hpp"
#include "camera_rig.hpp"
#include "inventory/inventory_config.hpp"
#include "inventory/inventory_drag.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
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
viewer::FPSController spawn(const viewer::CollisionWorld& world, float lower, float kilograms) {
    viewer::FPSController player;
    require(player.spawn({0, 1.7f, 0}, world), "Equipment fixture must spawn");
    viewer::PlayerAttributes attributes; attributes.setLowerBodyMuscleMass(lower);
    player.setMovementAttributes(attributes); player.setEquipmentMassKg(kilograms);
    return player;
}
void movement(const viewer::CollisionWorld& world) {
    struct Case { float strength, speed, penaltyScale; };
    for (const Case test : {Case{.5f, .875f, 2}, {.75f, .9375f, 1.5f},
                           {1, 1, 1}, {1.5f, 1.125f, .75f}, {2, 1.25f, .5f}}) {
        for (const float kilograms : {0.f, 20.f, 80.f}) {
            const float multiplier = 1 - kilograms * .005f * test.penaltyScale;
            auto player = spawn(world, test.strength, kilograms);
            near(player.movementSpeed(), 3 * test.speed * multiplier, "Equipment must reduce base walking speed");
            near(player.movementSpeed(true), 6 * test.speed * multiplier, "Equipment must reduce base forward running speed");
            near(player.movementSpeed(true, -1), 4.5f * test.speed * multiplier, "Equipment must reduce backwards running speed");
            near(player.movementSpeed(true, 0, 1), 5.25f * test.speed * multiplier, "Equipment must reduce sideways running speed");
            viewer::FPSInput input; input.yawDegrees = 0; input.forward = 1; input.run = true;
            player.update(player.config().fixedDt, input, world);
            near(player.movementState().horizontalVelocity.x, .08f * test.strength * multiplier,
                 "Equipment must reduce starting acceleration");
            for (const float direction : {0.f, -1.f}) {
                auto state = player.movementState(); state.horizontalVelocity = {3, 0}; player.restoreMovement(state);
                input.forward = direction;
                player.update(player.config().fixedDt, input, world);
                near(3 - player.movementState().horizontalVelocity.x, .16f * test.strength * multiplier,
                     "Equipment must reduce stopping and reversal deceleration");
            }
            auto state = player.movementState(); state.horizontalVelocity = {6, 0}; player.restoreMovement(state);
            input.forward = 1; input.swingMovementScale = 0;
            player.update(player.config().fixedDt, input, world);
            near(6 - player.movementState().horizontalVelocity.x, .16f * test.strength * multiplier,
                 "Equipment must reduce swing braking as well");
            viewer::FPSController restored; restored.restoreMovement(player.movementState());
            near(restored.movementSpeed(), 3 * test.speed * multiplier, "Movement replay must retain the equipment mass");
        }
    }
    auto player = spawn(world, 1, 20);
    auto state = player.movementState(); state.exertion.stamina = 0; player.restoreMovement(state);
    near(player.movementSpeed(true), 6 * .74f, "Weight and exhaustion penalties must each use base speed");
    viewer::FPSInput input; input.forward = 1; input.yawDegrees = 0;
    player.update(player.config().fixedDt, input, world);
    near(player.movementState().horizontalVelocity.x, .08f * .325f,
         "Weight and exhaustion penalties must each use base acceleration");
    player = spawn(world, 1, 20);
    state = player.movementState(); state.injuryMovement.speed = .8f;
    state.injuryMovement.forwardAcceleration = .6f;
    player.restoreMovement(state);
    near(player.movementSpeed(), 2.1f, "Weight and injury penalties must each use base speed");
    player.update(player.config().fixedDt, input, world);
    near(player.movementState().horizontalVelocity.x, .04f,
         "Weight and injury penalties must each use base acceleration");
    for (const auto stance : {viewer::PlayerStance::Crouched, viewer::PlayerStance::Prone}) {
        player = spawn(world, 1, 20);
        state = player.movementState(); state.stance = stance; player.restoreMovement(state);
        near(player.movementSpeed(), stance == viewer::PlayerStance::Crouched ? 1.5f : .75f,
             "Equipment must preserve crouched and prone speed caps");
    }
}
void jumping(const viewer::CollisionWorld& world) {
    struct Case { float strength, baseHeight, penalty; };
    for (const Case test : {Case{.5f, .75f, .4f}, {.75f, .875f, .3f},
                           {1, 1, .2f}, {1.5f, 1.25f, .15f}, {2, 1.5f, .1f}}) {
        auto player = spawn(world, test.strength, 80);
        viewer::FPSInput input; input.jump = true;
        float apex = player.feet().y;
        for (int tick = 0; tick < 180; ++tick) {
            player.update(player.config().fixedDt, input, world);
            apex = std::max(apex, player.feet().y);
        }
        near(apex, .735984f * test.baseHeight * (1 - test.penalty),
             "Weight must reduce actual jump height by a quarter percent per scaled kilogram", .025f);
        require(player.grounded(), "Weighted jump must still land without repeating");
    }
}
void limits(const viewer::CollisionWorld& world) {
    auto player = spawn(world, 1, 1000);
    viewer::FPSInput input; input.forward = 1; input.run = true; input.jump = true;
    player.update(.5f, input, world);
    near(player.feet().x, 0, "Extreme equipment mass must not reverse movement");
    near(player.movementSpeed(true), 0, "Speed penalties must stop at 100 percent");
    require(player.grounded() && std::isfinite(player.feet().y), "Zero jump height must leave valid ground support");
    auto state = player.movementState(); state.horizontalVelocity = {2, 0}; player.restoreMovement(state);
    input.swingMovementScale = 0;
    player.update(.1f, input, world);
    require(std::isfinite(player.feet().x) && std::isfinite(player.movementState().horizontalVelocity.x),
            "Zero acceleration and braking must never divide by zero");
    for (const float invalid : {-1.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        bool rejected = false;
        try { player.setEquipmentMassKg(invalid); } catch (const std::invalid_argument&) { rejected = true; }
        require(rejected, "Invalid equipment mass must be rejected");
        state = player.movementState(); state.equipmentMassKg = invalid; rejected = false;
        try { player.restoreMovement(state); } catch (const std::invalid_argument&) { rejected = true; }
        require(rejected, "Invalid checkpoint equipment mass must be rejected");
    }
    viewer::CameraRig rig(world, {-100, 0, -100}, {100, 1, 100}, 1);
    rig.setEquipmentMassKg(20);
    for (int transition = 0; transition < 2; ++transition) {
        require(rig.enterWalking(glm::vec3(0, 1.7f, 0)), "Equipment camera fixture must enter walking");
        near(rig.player().movementSpeed(true), 5.4f, "Camera mode transitions must preserve equipment mass");
        rig.enterFreeFly();
    }
}
void inventoryMass() {
    auto inventory = viewer::loadPlayerInventory(VIEWER_ITEM_ROOT);
    const float initial = inventory.carriedMassKg();
    require(initial > 20, "Starting equipment must contribute mass");
    require(inventory.consume(loadoutId("pistol_rounds_1"), 60), "Mass fixture must consume ammunition");
    near(inventory.carriedMassKg(), initial - .72f, "An empty stack must contribute zero mass");
    require(inventory.consume(loadoutId("duct_tape"), 1275), "Mass fixture must consume fractional metres");
    near(inventory.carriedMassKg(), initial - .72f - .006375f, "Metre stacks must use kilograms per displayed metre");
    const float mass = inventory.carriedMassKg();
    {
        viewer::InventoryDrag drag(inventory);
        require(drag.pickUp(loadoutId("sniper")), "Mass fixture must hold an inventory item");
        near(inventory.carriedMassKg(), mass, "Dragging must retain carried weight");
    }
    auto contents = viewer::loadInventoryContents(VIEWER_ITEM_ROOT);
    contents.owned.erase(loadoutId("sniper")); contents.placements.erase(loadoutId("sniper"));
    for (auto& shortcut : contents.hotbar) if (shortcut == loadoutId("sniper")) shortcut = {};
    require(inventory.synchronizeContents(std::move(contents)), "Mass fixture must remove an item");
    near(inventory.carriedMassKg(), initial - 5, "Transferred items must leave the carried mass total");

    // Use a standalone liquid fixture to keep the expected mass independent of starting supplies.
    viewer::ItemInventoryConfig definition;
    definition.name = "Container"; definition.type = "equipment"; definition.width = definition.height = 1;
    definition.model.massKg = .3f;
    viewer::LiquidContainerConfig liquid;
    liquid.capacityLitres = 2; liquid.initialFillLitres = 2; liquid.densityKgPerLitre = 1;
    liquid.footprint = liquid.opening = {{-.05f,-.05f},{.05f,-.05f},{.05f,.05f},{-.05f,.05f}};
    liquid.bottom = 0; liquid.top = .2f; liquid.rimHeight = .01f;
    definition.liquidContainer = liquid;
    viewer::InventoryContents supplies;
    supplies.owned.emplace(1, viewer::Item("container", definition, {}, {}).withId(1));
    supplies.placements.emplace(1, viewer::ItemPlacement{"body/belt/pocket", 0, 0});
    viewer::StorageLoadout storage;
    storage.equipment.push_back({"belt", "Belt", {{"pocket", "Pocket", 0, 0, {1, 1, 0}}}});
    viewer::PlayerInventory containers(storage, supplies);
    near(containers.carriedMassKg(), 2.3f, "Carried weight must include liquid and shell mass");
    require(containers.setLiquidFill(1, .5f), "Mass fixture must change liquid fill");
    near(containers.carriedMassKg(), .8f, "Changing liquid fill must immediately update carried mass");
}
} // namespace

int main() {
    try {
        const auto model = floor(); const viewer::CollisionWorld world(model);
        movement(world); jumping(world); limits(world); inventoryMass();
        std::cout << "Equipment movement penalties and carried mass passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
