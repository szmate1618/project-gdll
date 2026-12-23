#include "arena.hpp"
#include "melee_grip.hpp"
#include "inventory/item_config.hpp"
#include <stdexcept>

namespace multiplayer {
void configureArenaSession(Options& options) {
    options.arenaMode = true;
    options.raceMode = false;
    options.raceCheckpoints.clear();
    options.sessionLevel.clear();
    options.proceduralRace.reset(); options.proceduralRaceData.reset();
    options.zombieCount = arenaZombieCapacity;
    options.replicaZombieCount.reset();
    options.dogCount = 0;
    options.trees = options.forests = options.cars = options.birds = false;
    options.zombiePerception = true;
    options.spawn = glm::vec2(0,-10);
    options.dayNight = {12,0};
}
void constrainArenaCommand(Command& command, bool canAct) {
    command.slot=static_cast<std::uint8_t>(viewer::craftedSlot);
    command.switchItem.clear();
    command.sleepAction.reset();
    command.inventoryActions.clear();
    command.crafting=command.objectHandling=command.flashlight=command.reload=false;
    command.interactionDirection.reset();
    command.gripScroll=0;
    command.preserveEquippedSlot=command.contextAction=false;
    if (!canAct) {
        command.left=command.right=command.throwHeld=false;
        command.drag={};
        const float yaw=command.movement.yawDegrees;
        command.movement={}; command.movement.yawDegrees=yaw;
        command.cancelInteraction=true;
    }
}
viewer::PlayerInventory arenaInventory(const std::filesystem::path& root) {
    viewer::InventoryContents contents;
    auto axe = viewer::loadItem(root / "storage/items", "reference_axe");
    axe=axe.withCrafting(axe.inventory().model,{viewer::modelYMeleeGrip()});
    contents.owned.emplace("reference_axe",axe);
    // A single tool storage compartment keeps the standard inventory transactions valid.
    viewer::StorageLoadout storage;
    viewer::StorageEquipment tool;
    tool.id="arena_tool"; tool.name="ARENA AXE";
    viewer::StorageSlot slot; slot.id="axe"; slot.name="AXE";
    slot.grid.width=axe.inventory().width; slot.grid.height=axe.inventory().height;
    tool.slots.push_back(slot); storage.equipment.push_back(tool);
    contents.placements.emplace("reference_axe",viewer::ItemPlacement{viewer::bodyStorageReference("arena_tool","axe"),0,0,0});
    contents.hotbar[0]="reference_axe";
    return viewer::PlayerInventory(std::move(storage),std::move(contents));
}
viewer::Weapons arenaWeapons(const std::filesystem::path& root, const viewer::PlayerInventory& inventory) {
    viewer::Weapons weapons(root / "storage/weapons", root / "inventory.toml",true);
    weapons.synchronizeOwnership(inventory,viewer::craftedSlot,0);
    if (!weapons.equipCrafted(*inventory.find("reference_axe")))
        throw std::runtime_error("Cannot equip arena reference axe");
    weapons.retainOnly(viewer::craftedSlot);
    return weapons;
}
std::string arenaProgressLabel(const ArenaProgress& progress, std::uint32_t personalBest) {
    return "Arena | Wave " + std::to_string(progress.wave) + " | " + std::to_string(progress.remaining) +
        " remaining | Best " + std::to_string(personalBest) + (progress.finished ? " | Run ended" : "");
}
} // namespace multiplayer
