#include "loadout_ids.hpp"
#include "hand_inventory.hpp"
#include "furniture.hpp"
#include "inventory/pickup_placement.hpp"
#include "torch_item.hpp"
#include "water_interaction.hpp"
#include "inventory/inventory_config.hpp"
#include "weapon_reload.hpp"
#include "weapon_switch.hpp"
#include "collision_world.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void grippedPickups(const std::filesystem::path& root) {
    auto inventory = viewer::loadPlayerInventory(root);
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    viewer::CollisionWorld collision(viewer::Model{});
    viewer::Camera camera;
    camera.setPosition({0,1.65f,0});
    camera.setOrientation(-90,0);
    const auto center = camera.position() + camera.direction();
    const auto rag = inventory.definition("rag")->withTag("soaked_gasoline").withPartTag(0,"soaked_gasoline");
    const auto torch = rag.withCrafting(rag.inventory().model,{{}}).withId(101);
    const auto body = ground.place(torch,0,{},center);
    const auto sword = loadoutId("arming_sword");
    require(inventory.assignShortcut(9,sword), "Could not bind stored sword");
    const auto shortcuts = inventory.hotbar();
    const auto selected = weapons.equipped().itemId;
    auto full = inventory;
    const auto can = *inventory.definition("spray_white");
    viewer::ItemId next = 102;
    while (const auto spot = viewer::pickupPlacement(full,can,0))
        require(full.insert(can.withId(next++),0,*spot), "Could not fill remaining storage");
    const auto fullMass = full.carriedMassKg();
    require(!ground.pickUp(weapons,full,camera,collision) && !ground.equip(weapons,full,camera,collision,{}) &&
            ground.prop(body) && !full.owns(torch.id()) && full.hotbar()==shortcuts &&
            full.carriedMassKg()==fullMass && weapons.equipped().itemId==selected && !weapons.craftedItem(),
            "A full inventory and hotbar must reject both G and H without losing or equipping the torch");
    viewer::WeaponSwitch draw;
    require(draw.begin(weapons,full,viewer::craftedSlot,0,sword) && draw.update(weapons,full,30) &&
            weapons.equipped().itemId==sword, "Rejected pickup blocked a bound stored weapon");
    const auto before = inventory.carriedMassKg();
    require(ground.pickUp(weapons,inventory,camera,collision) && inventory.owns(torch.id()) &&
            inventory.hotbar()==shortcuts && inventory.owns(sword) && ground.count()==0 &&
            std::abs(inventory.carriedMassKg()-before-.04f)<1e-5f && viewer::equippedTorchItem(weapons,inventory),
            "With room, a full hotbar must allow pickup and count the equipped rag exactly once");
    require(viewer::soakCarriedCloth(inventory), "Submersion did not wet carried cloth");
    weapons.syncAmmo(inventory);
    require(weapons.craftedItem() && weapons.craftedItem()->hasTag("soaked_water") &&
            !viewer::equippedTorchItem(weapons,inventory) &&
            draw.begin(weapons,inventory,viewer::craftedSlot,40,sword) && draw.update(weapons,inventory,70) &&
            inventory.assignShortcut(9,torch.id()) && draw.begin(weapons,inventory,viewer::craftedSlot,80,torch.id()) &&
            draw.update(weapons,inventory,110) && !viewer::equippedTorchItem(weapons,inventory) &&
            ground.discard(weapons,inventory,camera,collision,{}) && ground.count()==1 &&
            ground.poses().front().entry.item.hasTag("soaked_water"),
            "A carried torch must stay extinguished through switches and a drop");
    ground.clear();

    viewer::PlayerInventory empty(inventory.storage(), {});
    weapons.synchronizeOwnership(empty,viewer::handlingSlot,0);
    const auto sofa = viewer::furnitureItem(viewer::FurnitureKind::Sofa);
    for (const auto& heavy : {sofa.withCrafting(sofa.inventory().model,{{}}).withId(201),
                              rag.withCrafting(sofa.inventory().model,{{}}).withId(202)}) {
        const auto id = ground.place(heavy,0,{},center);
        const auto fit = viewer::pickupPlacement(empty,heavy,0);
        require(fit && !ground.pickUp(weapons,empty,camera,collision) && !ground.equip(weapons,empty,camera,collision,{}) &&
                !ground.take(id,empty,weapons,*fit,center) && ground.prop(id) && empty.items().empty() &&
                weapons.slot()==viewer::handlingSlot, "Saved grips must respect the lift limit even without a furniture tag");
        ground.clear();
    }
}
}
int main() {
    try {
        const std::filesystem::path root(VIEWER_ITEM_ROOT);
        grippedPickups(root);
        auto inventory = viewer::loadPlayerInventory(root);
        viewer::Weapons weapons(root / "storage/weapons", root / "inventory.toml", true);
        auto physics = std::make_shared<viewer::PhysicsWorld>();
        viewer::BoxLayer boxes(physics);
        viewer::GroundItems ground(physics);
        viewer::CollisionWorld collision(viewer::Model{});
        viewer::DoorLayer doors({}, physics);
        viewer::PlayerInteraction interaction;
        viewer::HandInventory hand(inventory);
        viewer::Camera camera;
        camera.setPosition({0,1.65f,0});
        {
            viewer::PlayerInventory supplies(inventory.storage(), {});
            auto gear = weapons;
            gear.retainOnly(viewer::handlingSlot);
            viewer::HandInventory hands(supplies);
            const auto& model = inventory.find(loadoutId("hunting_knife"))->inventory().model;
            const auto stone = ground.instances().create(viewer::Item("world_prop_1", inventory.find(loadoutId("hunting_knife"))->inventory(), {},
                {"stone", "throwable", "replenishable"}).withModel(model).withFootprint(1,1));
            const auto spare = ground.instances().create(viewer::Item("world_prop_2", stone.inventory(), {}, stone.tags()).withModel(model));
            const auto vest = "body/tactical_vest/upper_left";
            require(supplies.insert(stone,0,{vest,0,0}) && supplies.insert(spare,0,{"backpack/tactical_backpack/main",0,0}) &&
                    hands.begin(stone.id()), "Could not retrieve a ready stone");
            hands.update(10, camera, interaction, boxes, ground, gear, collision);
            require(interaction.grabbing() && interaction.press(viewer::Hand::Throw, camera, doors, boxes, collision, 1),
                    "Could not charge a physical throw");
            interaction.release(viewer::Hand::Throw, camera, doors, boxes, collision, 2);
            hands.update(0, camera, interaction, boxes, ground, gear, collision);
            require(!supplies.owns(stone.id()) && ground.count() == 1 && supplies.vacantSlots().size() == 1,
                    "A charged throw must leave the ready position reserved");
            gear.replenishReadyAccess(supplies);
            require(supplies.placements().at(spare.id()).storage == vest && supplies.vacantSlots().empty() &&
                    ground.poses().front().entry.item.id() == stone.id(), "Refill must move a different stone and leave the thrown one alone");
            ground.erase(ground.poses().front().entry.id);
        }
        {
            const auto quantity=inventory.quantity(loadoutId("pistol_rounds_1"));
            require(inventory.setQuantity(loadoutId("pistol_rounds_1"),0) && !hand.begin(loadoutId("pistol_rounds_1")) && !hand.active(),
                "An empty stack must not start a physical retrieval");
            require(inventory.setQuantity(loadoutId("pistol_rounds_1"),quantity),"Could not restore the ammo stack fixture");
        }
        const auto original = inventory.placements().at(loadoutId("pistol"));
        const auto update = [&](double seconds) { hand.update(seconds, camera, interaction, boxes, ground, weapons, collision); };
        {
            viewer::InventoryDrag page(inventory);
            require(page.pickUp(loadoutId("pistol")) && !hand.active(), "A full-page drag must not become a physical hand transaction");
            hand.release(interaction, ground, weapons);
            require(page.held().has_value(), "Releasing an inactive physical hand must not cancel the full-page transaction");
            page.cancel();
        }
        require(hand.begin(loadoutId("pistol")), "Could not start retrieval");
        const auto expected = viewer::inventoryAccess(inventory.layout().at(original.storage),
            viewer::inventoryRectangle(*inventory.find(loadoutId("pistol")), original)).seconds;
        require(hand.duration() == expected && expected > 0, "Retrieval must use the item's calculated source access");
        update(expected * .5);
        require(ground.count() == 0 && !interaction.grabbing(), "Retrieval created a physical grip before access completed");
        hand.release(interaction, ground, weapons);
        require(!hand.active() && inventory.placements().at(loadoutId("pistol")).storage == original.storage && ground.count() == 0,
            "Releasing an unfinished retrieval must restore inventory without dropping an item");
        require(hand.begin(loadoutId("pistol")), "Could not restart retrieval"); update(expected);
        require(interaction.heldProp() && ground.count() == 1 && hand.active(), "Completed retrieval must create an ordinary physical grip");
        const auto heldId = ground.poses()[0].entry.id;
        auto otherInventory = viewer::loadPlayerInventory(root);
        viewer::InventoryDrag otherDrag(otherInventory); require(otherDrag.pickUp(loadoutId("pistol")), "Could not create foreign fixture");
        require(otherDrag.release(), "Could not release foreign fixture");
        auto otherWeapons = weapons; otherWeapons.discard(0);
        require(!ground.take(heldId, otherInventory, otherWeapons, original, {0,0,0}), "A reserved physical preview was acquired by another player");
        interaction.update(camera, .1f, doors, boxes, collision, .1); update(.1);
        require(hand.store(interaction, ground, weapons), "Could not return a continuously held item");
        const auto restored = inventory.placements().at(loadoutId("pistol"));
        require(restored.storage == original.storage && restored.x == original.x && restored.y == original.y &&
            restored.rotation == original.rotation && ground.count() == 0 && weapons.state(0).loaded == 12,
            "Continuously held items must return to their exact original location with their magazine intact");
        require(hand.begin(loadoutId("pistol")), "Could not retrieve removed-body fixture"); update(expected);
        ground.erase(ground.poses()[0].entry.id); update(0);
        require(!hand.active() && inventory.owns(loadoutId("pistol")) && weapons.state(0).owned,
            "A removed preview body must restore inventory and weapon ownership");
        require(hand.begin(loadoutId("pistol")), "Could not retrieve for drop"); update(expected);
        hand.release(interaction, ground, weapons);
        require(!inventory.owns(loadoutId("pistol")) && !weapons.state(0).owned && ground.count() == 1,
            "Mouse release must transfer inventory and weapon ownership to the ground exactly once");
        const auto droppedId = ground.poses()[0].entry.id;
        require(interaction.grip(camera, boxes, *ground.prop(droppedId)), "Could not regrab dropped item");
        require(hand.store(interaction, ground, weapons), "Could not store regrabbed item");
        require(inventory.placements().at(loadoutId("pistol")).storage == "body/hip_holster/holster" &&
            weapons.state(0).owned && weapons.state(0).loaded == 12 && ground.count() == 0,
            "A regrabbed pistol must use the fastest available slot and preserve its magazine");

        const auto raisedId = ground.add(*inventory.find(loadoutId("pistol_rounds_1")), 7, {}, {1.4f,2.5f,-.7f});
        require(interaction.grip(camera, boxes, *ground.prop(raisedId)), "Could not grip lifted-item fixture");
        require(hand.store(interaction, ground, weapons) && ground.count() == 0 && inventory.ammoCount("pistol_rounds") == 127,
            "A held item lifted beyond ground-query reach must still fit into storage");

        // Fill the only general-purpose cell. The remaining holster rejects ammo.
        auto storage = viewer::loadStorageLoadout(root / "storage"); storage.backpack->grid = {1,1,0};
        storage.backpack->slots.clear();
        storage.equipment.resize(1);
        auto fullItem = inventory.find(loadoutId("pistol_rounds_1"))->withId(103);
        viewer::InventoryContents fullContents;
        fullContents.owned.emplace(103, fullItem); fullContents.quantities.emplace(103, fullItem.inventory().maxStack);
        fullContents.placements.emplace(103, viewer::ItemPlacement{"backpack/tactical_backpack/main",0,0,0});
        viewer::PlayerInventory full(storage, fullContents);
        viewer::HandInventory fullHand(full);
        const auto extraId = ground.add(*inventory.find(loadoutId("pistol_rounds_1")), 7, {}, {0,1,0});
        require(interaction.grip(camera, boxes, *ground.prop(extraId)), "Could not grab full-backpack fixture");
        require(!fullHand.store(interaction, ground, weapons) && !interaction.grabbing() && ground.count() == 1 &&
            full.items().size() == 1, "A full backpack must release the physical item without changing ownership");
        require(fullHand.rejectedStores() == 1, "A rejected return must publish feedback exactly once");
        require(!fullHand.store(interaction, ground, weapons) && fullHand.rejectedStores() == 1,
            "Releasing an empty hand must not report an inventory rejection");
        require(interaction.grip(camera, boxes, *ground.prop(extraId)), "Could not regrab a rejected pickup fixture");
        require(!fullHand.pickUp(interaction, ground, weapons, camera, collision) && interaction.grabbing() &&
            ground.count() == 1 && fullHand.rejectedStores() == 2,
            "G must preserve the physical grip when no compatible storage is free");
        interaction.cancel();
        require(hand.rejectedStores() == 0, "Successful returns must not report a rejection");
        {
            auto reservedContents = fullContents;
            reservedContents.owned.emplace(loadoutId("pistol"), *inventory.find(loadoutId("pistol")));
            reservedContents.placements.emplace(loadoutId("pistol"), original);
            viewer::PlayerInventory reservedInventory(storage, reservedContents);
            viewer::HandInventory reservedHand(reservedInventory);
            auto reservedWeapons = weapons;
            reservedWeapons.synchronizeOwnership(reservedInventory, 0, 7);
            viewer::GroundItems reservedGround(physics);
            viewer::PlayerInteraction reservedInteraction;
            require(reservedHand.begin(loadoutId("pistol")), "Could not retrieve a reserved full-backpack fixture");
            reservedHand.update(reservedHand.duration(), camera, reservedInteraction, boxes, reservedGround, reservedWeapons, collision);
            viewer::WeaponReload reload;
            require(reload.begin(reservedWeapons, reservedInventory, 0), "Could not start the conflicting reload");
            require(!reservedHand.pickUp(reservedInteraction, reservedGround, reservedWeapons, camera, collision) &&
                reservedHand.active() && reservedInteraction.grabbing() && reservedInventory.owns(loadoutId("pistol")) &&
                reservedInventory.held() && reservedWeapons.state(0).loaded == 7 && reservedGround.count() == 1,
                "A reload must preserve a reserved preview transaction and its magazine");
            reload.cancel(reservedWeapons);
            require(reservedHand.store(reservedInteraction, reservedGround, reservedWeapons) &&
                reservedInventory.placements().at(loadoutId("pistol")).storage == original.storage && reservedGround.count() == 0,
                "A rejected pickup must retain the original-location return privilege");
        }
        require(hand.begin(loadoutId("pistol")), "Could not start lost-grip fixture"); update(hand.duration());
        const auto lostId = *ground.idOf(*interaction.heldProp());
        interaction.cancel();
        require(!ground.take(lostId, otherInventory, otherWeapons, original, {0,0,0}),
            "A lost grip must stay reserved until its owning transaction observes the drop");
        update(0);
        require(!hand.active() && !inventory.owns(loadoutId("pistol")) && !weapons.state(0).owned,
            "A lost grip must end the original-location return privilege and commit ownership");
        {
            auto swapInventory = viewer::loadPlayerInventory(root);
            viewer::Weapons swapWeapons(root / "storage/weapons", root / "inventory.toml", true);
            viewer::GroundItems swapGround(physics);
            viewer::PlayerInteraction swapInteraction;
            viewer::HandInventory swapHand(swapInventory);
            swapWeapons.equip(1);
            require(swapHand.begin(loadoutId("pistol")), "Could not retrieve a pistol for G pickup");
            swapHand.update(swapHand.duration(), camera, swapInteraction, boxes, swapGround, swapWeapons, collision);
            require(swapHand.pickUp(swapInteraction, swapGround, swapWeapons, camera, collision) &&
                swapInventory.placements().at(loadoutId("pistol")).storage == "body/hip_holster/holster" &&
                swapWeapons.slot() == 1 && swapWeapons.state(0).loaded == 12 && !swapHand.active() && swapGround.count() == 0,
                "G must move a reserved preview into the fastest slot without equipping it");
            require(swapHand.begin(loadoutId("pistol")), "Could not retrieve an equip-swap fixture");
            swapHand.update(swapHand.duration(), camera, swapInteraction, boxes, swapGround, swapWeapons, collision);
            require(swapHand.equip(swapInteraction, swapGround, swapWeapons, camera, collision, {}),
                "A reserved physical inventory preview must support equip-and-drop");
            require(!swapHand.active() && !swapInteraction.grabbing() && swapInventory.owns(loadoutId("pistol")) &&
                !swapInventory.owns(loadoutId("submachine_gun")) && swapWeapons.slot() == 0 && swapWeapons.state(0).loaded == 12 &&
                swapGround.count() == 1 && swapGround.poses()[0].entry.weapon->slot == 1 &&
                swapGround.poses()[0].entry.weapon->loaded == 30,
                "Equip-and-drop must commit the preview once and preserve both magazines");
            require(swapHand.begin(loadoutId("pistol")), "Could not retrieve a same-weapon equip fixture");
            swapHand.update(swapHand.duration(), camera, swapInteraction, boxes, swapGround, swapWeapons, collision);
            require(swapHand.equip(swapInteraction, swapGround, swapWeapons, camera, collision, {}) &&
                swapGround.count() == 1 && swapWeapons.slot() == 0 && swapInventory.owns(loadoutId("pistol")),
                "Equipping the selected reserved weapon must not drop an unrelated automatic fallback weapon");
        }
        {
            auto craftInventory = viewer::loadPlayerInventory(root);
            viewer::Weapons craftWeapons(root / "storage/weapons", root / "inventory.toml", true);
            viewer::GroundItems craftGround(physics);
            viewer::PlayerInteraction craftInteraction;
            viewer::HandInventory craftHand(craftInventory);
            viewer::Camera craftCamera; craftCamera.setPosition({10,2,0});
            craftInteraction.setCraftingMode(true, &craftGround);
            for (const auto id : {loadoutId("pistol"), loadoutId("duct_tape")}) {
                const auto source = craftInventory.placements().at(id);
                const int originalQuantity = craftInventory.quantity(id);
                require(craftHand.begin(id, true) && craftHand.remaining() == 0 && craftHand.duration() == 0,
                        "Leaving a Crafting drawer must start placement without an access delay");
                craftHand.update(0,craftCamera,craftInteraction,boxes,craftGround,craftWeapons,collision);
                require(craftInteraction.grabbing() && craftGround.count() == 1 &&
                        craftGround.poses().front().entry.item.id() == id &&
                        craftGround.poses().front().entry.quantity == originalQuantity &&
                        glm::distance(craftInteraction.heldProp()->center(),
                            craftCamera.position()+craftCamera.direction()*.7f) < 1e-5f,
                        "A dragged Crafting item must expose its 3D world pose on the first update");
                require(craftHand.store(craftInteraction,craftGround,craftWeapons) && craftGround.count() == 0 &&
                        craftInventory.placements().at(id).storage == source.storage &&
                        craftInventory.placements().at(id).x == source.x &&
                        craftInventory.placements().at(id).y == source.y &&
                        craftInventory.placements().at(id).rotation == source.rotation &&
                        craftInventory.quantity(id) == originalQuantity && craftWeapons.state(0).loaded == 12,
                        "Returning an immediate preview must restore its inventory placement, quantity and magazine");
            }
            const int quantity = craftInventory.quantity(loadoutId("nails"));
            require(craftHand.begin(loadoutId("nails"), true) && craftInventory.quantity(loadoutId("nails")) == quantity-1 &&
                    craftInventory.placements().count(loadoutId("nails")),
                    "Crafting must retrieve one nail while leaving its stack in inventory");
            require(craftHand.remaining() == 0, "A single nail must also be available immediately");
            craftHand.finishCraftingPlacement(craftInteraction,craftGround,craftWeapons);
            craftHand.update(0,craftCamera,craftInteraction,boxes,craftGround,craftWeapons,collision);
            require(!craftHand.active() && craftInteraction.grabbing() && craftGround.count() == 1 &&
                    craftGround.poses()[0].entry.quantity == 1 && craftGround.poses()[0].entry.item.id() != loadoutId("nails"),
                    "A same-frame drag release must immediately park exactly one nail");
            const auto parked = craftInteraction.heldProp()->center();
            for (int frame=0;frame<60;++frame) physics->step(1.f/60);
            require(glm::distance(craftInteraction.heldProp()->center(),parked) < .001f,
                    "Inventory crafting items must remain suspended after placement release");
            require(craftHand.store(craftInteraction,craftGround,craftWeapons) &&
                    craftInventory.quantity(loadoutId("nails")) == quantity && craftGround.count() == 0,
                    "Returning a placed nail must merge just one nail back into its stack");
            require(craftHand.begin(loadoutId("nails"),true), "Could not begin cancelled nail retrieval");
            craftHand.release(craftInteraction,craftGround,craftWeapons);
            require(craftInventory.quantity(loadoutId("nails")) == quantity,
                    "Cancelling before the first preview update must refund the reserved nail");
            require(craftHand.begin(loadoutId("nails"),true), "Could not begin reserved nail return");
            craftHand.update(craftHand.duration(),craftCamera,craftInteraction,boxes,craftGround,craftWeapons,collision);
            require(craftHand.store(craftInteraction,craftGround,craftWeapons) &&
                    craftInventory.quantity(loadoutId("nails")) == quantity && craftGround.count() == 0,
                    "Returning an active single-nail preview must restore exactly one nail");
            const auto broom = craftGround.place(*craftInventory.find(loadoutId("broom")),0,{},parked);
            require(craftInteraction.grip(craftCamera,boxes,*craftGround.prop(broom)), "Could not grip broom for rejected craft store");
            require(!fullHand.store(craftInteraction,craftGround,craftWeapons) && craftInteraction.grabbing(),
                    "A rejected crafting store must retain the suspended grip");
            craftInteraction.cancel();
        }
        {
            // Rejecting a pickup must leave the physical grip intact for another attempt.
            auto customInventory=viewer::PlayerInventory(storage,fullContents);
            viewer::Weapons customWeapons(root/"storage/weapons",root/"inventory.toml",false);
            viewer::GroundItems customGround(physics);
            viewer::PlayerInteraction customInteraction;
            viewer::HandInventory customHand(customInventory);
            auto starting=viewer::loadPlayerInventory(root);
            const auto model=starting.find(loadoutId("broom"))->inventory().model;
            const viewer::ItemGrip grip{{.025f,.3f,-.015f},glm::angleAxis(.5f,glm::vec3(0,1,0))};
            const auto custom=starting.find(loadoutId("broom"))->withCrafting(model,{grip}).withId(102);
            customWeapons.synchronizeOwnership(customInventory,viewer::handlingSlot,0);
            const auto id=customGround.place(custom,0,{},camera.position()+camera.direction()*.7f);
            require(customInteraction.grip(camera,boxes,*customGround.prop(id)),"Could not grip a world custom item");
            require(!customHand.pickUp(customInteraction,customGround,customWeapons,camera,collision) &&
                    !customHand.equip(customInteraction,customGround,customWeapons,camera,collision,{}) &&
                    customInteraction.grabbing() && customInteraction.heldProp()==customGround.prop(id) && customGround.count()==1 &&
                    !customWeapons.craftedItem() && customInventory.items().size()==1 && customInventory.hotbar()[0].empty(),
                    "A failed pickup must keep the actual grip and leave the hotbar alone");
            customInventory=viewer::PlayerInventory(starting.storage(),{});
            require(customHand.pickUp(customInteraction,customGround,customWeapons,camera,collision) &&
                    !customInteraction.grabbing() && customGround.count()==0 && customWeapons.slot()==viewer::craftedSlot &&
                    customWeapons.craftedItem() && customInventory.placements().count(custom.id()) &&
                    customInventory.hotbar()[0]==custom.id() && !customInventory.shortcutGround(custom.id()),
                    "G must store the gripped item and select its exact instance");
            viewer::WeaponSwitch draw;
            require(customWeapons.equip(viewer::handlingSlot) &&
                    !draw.begin(customWeapons,customInventory,viewer::craftedSlot,0,9999) &&
                    draw.begin(customWeapons,customInventory,viewer::craftedSlot,0,customInventory.hotbar()[0].item) &&
                    draw.update(customWeapons,customInventory,10) && customWeapons.equipped().itemId==custom.id(),
                    "The shortcut must reselect only the exact stored item");
            require(customGround.discard(customWeapons,customInventory,camera,collision,{}) &&
                    !customWeapons.craftedItem() && customGround.count()==1,
                    "Dropping a custom item must transfer the complete held copy back to the ground");
            const auto droppedPoses=customGround.poses();
            const auto& dropped=droppedPoses[0].entry;
            require(dropped.item.id()==custom.id() && customInventory.shortcutGround(custom.id())==dropped.id &&
                    dropped.item.grips().size()==1 && !dropped.weapon &&
                    glm::distance(dropped.item.grips()[0].position,grip.position)<1e-6f &&
                    std::abs(glm::dot(dropped.item.grips()[0].rotation,grip.rotation))>.999999f &&
                    dropped.item.inventory().model.parts.size()==model.parts.size(),
                    "Custom drops must retain primitive geometry and the exact grip frame");
            require(customInteraction.grip(camera,boxes,*customGround.prop(dropped.id)) &&
                    customHand.pickUp(customInteraction,customGround,customWeapons,camera,collision) &&
                    customWeapons.craftedItem()->grips().size()==1 && customGround.count()==0 &&
                    !customInventory.shortcutGround(custom.id()) && customInventory.hotbar()[1].empty(),
                    "A dropped crafted tool must equip again with its saved grip");
        }
        {
            auto starting=viewer::loadPlayerInventory(root);
            const auto custom=starting.find(loadoutId("pistol"))->withCrafting(starting.find(loadoutId("broom"))->inventory().model,
                {{{.02f,.3f,0},glm::quat(1,0,0,0)}}).withId(101);
            auto contents=fullContents;
            contents.owned.emplace(custom.id(),custom); contents.placements.emplace(custom.id(),original);
            viewer::PlayerInventory customInventory(storage,contents);
            viewer::Weapons customWeapons(root/"storage/weapons",root/"inventory.toml",false);
            customWeapons.synchronizeOwnership(customInventory,viewer::handlingSlot,0);
            viewer::GroundItems customGround(physics);
            viewer::PlayerInteraction customInteraction;
            viewer::HandInventory customHand(customInventory);
            require(customHand.begin(custom.id()),"Could not retrieve a reserved custom preview");
            customHand.update(customHand.duration(),camera,customInteraction,boxes,customGround,customWeapons,collision);
            require(customHand.active() && customInventory.held() && customInteraction.grabbing() && customGround.count()==1,
                    "Retrieving a custom tool must create an ordinary reserved physical preview");
            require(customHand.pickUp(customInteraction,customGround,customWeapons,camera,collision) &&
                    !customHand.active() && !customInventory.held() && !customInteraction.grabbing() && customGround.count()==0 &&
                    customInventory.placements().at(custom.id()).storage==original.storage && customWeapons.slot()==viewer::craftedSlot &&
                    customWeapons.craftedItem() && customWeapons.craftedItem()->id()==custom.id(),
                    "G must use the compatible holster for a gripped item even with a full backpack");
            require(customHand.begin(custom.id()),"Could not retrieve the equipped custom item for release");
            customHand.update(customHand.duration(),camera,customInteraction,boxes,customGround,customWeapons,collision);
            customHand.release(customInteraction,customGround,customWeapons);
            require(!customInventory.owns(custom.id()) && !customWeapons.craftedItem() && customGround.count()==1,
                    "Releasing a retrieved equipped custom item must not retain a second equipped copy");
        }
        std::cout << "Hand inventory checks passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
