#include "inventory_state.hpp"
#include "campaign_checkpoint.hpp"
#include "inventory/crafted_item.hpp"
#include "inventory/inventory_config.hpp"
#include "collision_world.hpp"
#include "weapons.hpp"
#include "physics_world.hpp"
#include "prop_item_geometry.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
template<class Action> void rejects(Action action,const char* message) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
multiplayer::Snapshot roundTrip(const multiplayer::Snapshot& snapshot) {
    const auto bytes=multiplayer::encode(snapshot);
    return std::get<multiplayer::Snapshot>(multiplayer::decode(bytes.data(),bytes.size()));
}
void carriedWeaponSnapshots(const viewer::PlayerInventory& catalog, const std::filesystem::path& root) {
    viewer::InventoryContents empty;
    viewer::PlayerInventory owner(catalog.storage(), empty);
    const auto pack = viewer::backpackStorageReference(catalog.storage().backpack->id);
    const auto pistol = *catalog.find("pistol");
    const auto spare = pistol.renamed("pistol_2");
    viewer::Weapons weapons(root / "storage/weapons", root / "inventory.toml", true);
    require(owner.insert(pistol, 0, {pack, 0, 0, 0}) && owner.insert(spare, 0, {pack, 0, 3, 0}) &&
            owner.insert(*catalog.find("pistol_rounds_1"), 7, {pack, 0, 6, 0}) &&
            owner.assignShortcut(2, pistol.id()) && owner.assignShortcut(7, spare.id()) &&
            weapons.storeWeapon(spare, {0, 3, 42}) && weapons.equip(0, spare.id()), "Two-pistol fixture");
    multiplayer::PlayerState player;
    player.id = 1;
    player.equippedItem = spare.id();
    player.loaded = 3;
    player.inventoryState = multiplayer::captureInventory(owner, &weapons);
    multiplayer::Snapshot packet;
    packet.players.push_back(player);
    const auto valid = roundTrip(packet).players.front();
    auto inventory = catalog;
    require(multiplayer::applyInventory(inventory, catalog, *valid.inventoryState), "Replica rejected pistol placements");
    require(inventory.hotbar()[2] == pistol.id() && inventory.hotbar()[7] == spare.id() &&
            inventory.placements().at(pistol.id()).y == 0 && inventory.placements().at(spare.id()).y == 3,
            "The two pistols lost their separate inventory positions or shortcuts");
    viewer::Weapons replica(root / "storage/weapons", root / "inventory.toml", true);
    multiplayer::applyCarriedWeapons(replica, inventory, valid);
    const auto intact = [&] {
        return replica.equipped().itemId == spare.id() && replica.equipped().loaded == 3 &&
               replica.equipped().readyAt == 42 && replica.carriedWeapon("pistol").value().loaded == 12;
    };
    require(intact(), "Round trip swapped the selected and stowed magazines");
    const auto reject = [&](auto change, const char* message) {
        auto state = valid;
        change(state, state.inventoryState->items);
        rejects([&] { multiplayer::applyCarriedWeapons(replica, inventory, state); }, message);
        require(intact(), "Rejected weapon snapshot partially replaced the current loadout");
    };
    reject([](auto& state, auto&) { state.equippedItem = "missing"; }, "Unknown equipped instance accepted");
    reject([](auto& state, auto&) { state.equippedItem = "pistol"; }, "Wrong equipped copy accepted");
    reject([](auto& state, auto&) { state.slot = 1; }, "Pistol equipped in the SMG slot");
    reject([](auto& state, auto&) { state.slot = viewer::punchSlot; }, "Pistol selected while unarmed");
    reject([](auto& state, auto&) { ++state.loaded; }, "Equipped round count disagrees with magazine");
    reject([](auto&, auto& entries) { entries.front().weapon.reset(); }, "Missing stowed magazine accepted");
    reject([](auto&, auto& entries) { entries.front().weapon->loaded = 13; }, "Overfilled stowed magazine accepted");
    reject([](auto&, auto& entries) { entries.front().weapon->readyAt = std::numeric_limits<double>::quiet_NaN(); },
           "Invalid stowed cooldown accepted");
    reject([](auto&, auto& entries) { entries.erase(entries.begin()); }, "Invented a magazine for an omitted pistol");
    reject([](auto&, auto& entries) { entries.front() = entries.at(1); }, "Duplicate weapon instance accepted");
    reject([](auto&, auto& entries) { entries.front() = entries.back(); }, "Duplicate ammo hid an omitted pistol");
}
void ungrippedTransfers(const viewer::PlayerInventory& catalog,const std::filesystem::path& root) {
    viewer::ItemInventoryConfig config; config.name="Imported crate"; config.type="equipment";
    config.width=2; config.height=3; config.acoustics="crate";
    viewer::ItemModelConfig model; model.massKg=2;
    model.parts.push_back({"body",viewer::ItemModelShape::Box,"wood",{0,0,0},{.2f,.3f,.4f},{.4f,.2f,.1f},{.2f,.4f}});
    model.mesh={{{-.1f,-.15f,.2f},{0,0,1},{.2f,.3f,.4f}},{{.1f,-.15f,.2f},{0,0,1},{.4f,.5f,.6f}},{{0,.15f,.2f},{0,0,1},{.6f,.7f,.8f}}};
    const auto item=viewer::Item("generated_wood_box",config,{}, {"wood","crafting"}).withModel(model).renamed("lifted_crate_1");
    viewer::InventoryContents empty; empty.skills=catalog.skills();
    viewer::PlayerInventory owner(catalog.storage(),empty), replica(catalog.storage(),empty);
    const auto reference=viewer::backpackStorageReference(catalog.storage().backpack->id);
    require(owner.insert(item,0,{reference,0,0,0}),"Could not insert an imported ungripped object");
    multiplayer::Snapshot snapshot; multiplayer::PlayerState player; player.id=1;
    player.inventoryState=multiplayer::captureInventory(owner); snapshot.players.push_back(player);
    const auto decoded=roundTrip(snapshot);
    require(decoded.players[0].inventoryState->items[0].crafted && decoded.players[0].inventoryState->items[0].crafted->grips.empty(),
        "An ungripped custom item must carry its full definition on the wire");
    bool changed=false;
    require(multiplayer::applyInventory(replica,catalog,*decoded.players[0].inventoryState,&changed) && changed,
        "A replica must accept an imported object without a catalog entry or combat grip");
    const auto* restored=replica.find(item.id());
    require(restored && restored->custom() && !restored->crafted() && restored->inventory().width==2 && restored->inventory().height==3 &&
            restored->tags()==item.tags() && restored->inventory().model.mesh.size()==3 && restored->inventory().model.mesh[1].color==model.mesh[1].color &&
            !restored->inventory().meleeDamage && !restored->inventory().model.parts[0].massKg,
        "An imported object's footprint, tags, and exact colored visual triangles must survive inventory replication");
    require(multiplayer::applyInventory(replica,catalog,*decoded.players[0].inventoryState,&changed) && !changed,
        "Identical ungripped definitions must not continually rebuild the inventory");
    auto edited=*decoded.players[0].inventoryState; edited.items[0].crafted->model.mesh[0].color.x=.9f;
    require(multiplayer::applyInventory(replica,catalog,edited,&changed) && changed &&
            replica.find(item.id())->inventory().model.mesh[0].color.x==.9f,
        "Changing the visual mesh on a stable imported item must refresh its definition");
    viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>()), replicaGround(std::make_shared<viewer::PhysicsWorld>(),true);
    viewer::InventoryDrag drag(owner); viewer::CollisionWorld collision(viewer::Model{});
    require(drag.pickUp(item.id()) && ground.drop(owner,drag,weapons,{}, {0,0,-1},collision),
        "An ungripped imported object must use the ordinary inventory-to-ground transfer");
    multiplayer::Snapshot dropped; dropped.groundItems=multiplayer::captureGround(ground,{});
    const auto transferred=roundTrip(dropped); multiplayer::applyGround(replicaGround,catalog,transferred.groundItems);
    const auto pose=replicaGround.poses()[0];
    require(pose.entry.item.custom() && !pose.entry.item.crafted() && pose.entry.item.inventory().model.mesh.size()==3 &&
            pose.entry.item.inventory().model.mesh[2].position==model.mesh[2].position,
        "A ground replica must retain the imported object's actual visual mesh without requiring a grip");
    const auto source=ground.poses()[0];
    require(ground.take(source.entry.id,owner,weapons,{reference,0,0,0},source.body.center) && owner.find(item.id())->custom(),
        "An imported ground object must return to inventory without losing its custom marker");
    auto invalid=decoded; invalid.players[0].slot=static_cast<std::uint8_t>(viewer::craftedSlot);
    invalid.players[0].equippedCrafted=decoded.players[0].inventoryState->items[0].crafted;
    rejects([&] { multiplayer::encode(invalid); },"An ungripped custom definition must not become combat equipment");
    invalid=decoded; invalid.players[0].inventoryState->items[0].crafted->model.mesh.pop_back();
    rejects([&] { multiplayer::encode(invalid); },"Wire accepted an incomplete imported visual triangle");
    invalid=decoded; invalid.players[0].inventoryState->items[0].crafted->model.mesh[0].color.x=std::numeric_limits<float>::quiet_NaN();
    rejects([&] { multiplayer::encode(invalid); },"Wire accepted a nonfinite visual mesh color");
}
bool exact(glm::vec3 a,glm::vec3 b) {
    for (int axis=0;axis<3;++axis) {
        std::uint32_t left=0,right=0;
        std::memcpy(&left,&a[axis],sizeof(float)); std::memcpy(&right,&b[axis],sizeof(float));
        if (left!=right) return false;
    }
    return true;
}
void fullBottleBackpack(const viewer::PlayerInventory& catalog) {
    const auto visual=viewer::loadModel(std::filesystem::path(VIEWER_DOODAD_ASSETS)/"beer_bottle.glb");
    const auto center=(visual.boundsMin+visual.boundsMax)*.5f;
    viewer::ItemModelConfig model; model.massKg=.35f;
    model.parts.push_back({"body",viewer::ItemModelShape::Box,"unknown",{},visual.boundsMax-visual.boundsMin,{.3f,.12f,.035f}});
    model.mesh=viewer::propItemVisual(visual,glm::translate(glm::mat4(1),-center));
    require(model.mesh.size()==132,"The representative bottle must retain the real 44-triangle visual mesh");
    viewer::ItemInventoryConfig config; config.name="Beer bottle"; config.type="equipment";
    config.width=config.height=1; config.acoustics="beer_bottle";
    const auto bottle=viewer::Item("world_bottle",config,{}, {"crafting"}).withModel(model);
    viewer::InventoryContents empty; empty.skills=catalog.skills();
    viewer::PlayerInventory backpack(catalog.storage(),empty);
    const auto reference=viewer::backpackStorageReference(catalog.storage().backpack->id);
    for (int y=0;y<10;++y) for (int x=0;x<8;++x)
        require(backpack.insert(bottle.renamed("bottle_"+std::to_string(y*8+x)),0,{reference,x,y,0}),
            "Eighty one-cell world bottles must fit the authored 8x10 backpack");
    multiplayer::Snapshot snapshot; multiplayer::PlayerState player; player.id=1;
    player.slot=static_cast<std::uint8_t>(viewer::handlingSlot); player.inventoryState=multiplayer::captureInventory(backpack);
    snapshot.players.push_back(player);
    const auto rawMeshBytes=80*(4+bottle.inventory().model.mesh.size()*9*sizeof(float));
    require(rawMeshBytes>multiplayer::maxMessageBytes,"The regression must exceed the packet limit with raw mesh floats alone");
    const auto bytes=multiplayer::encode(snapshot);
    require(bytes.size()<160*1024,"A full real-prop backpack must leave room in the existing snapshot budget");
    const auto decoded=std::get<multiplayer::Snapshot>(multiplayer::decode(bytes.data(),bytes.size()));
    require(decoded.players[0].inventoryState->items.size()==80,"Mesh interning must preserve all eighty inventory records");
    for (const auto& entry:decoded.players[0].inventoryState->items) {
        require(entry.crafted && entry.crafted->model.mesh.size()==132,"An interned mesh lost its complete triangle stream");
        for (std::size_t vertex=0;vertex<132;++vertex) {
            const auto& actual=entry.crafted->model.mesh[vertex]; const auto& expected=bottle.inventory().model.mesh[vertex];
            require(exact(actual.position,expected.position) && exact(actual.normal,expected.normal) && exact(actual.color,expected.color),
                "Independent mesh dictionaries must preserve all float bits and vertex/material seams exactly");
        }
    }
    // Locate the first bounded mesh stream, then damage only its dictionary.
    const std::vector<std::uint8_t> prefix{132,0,0,0,1,24,0,0,0};
    const auto found=std::search(bytes.begin(),bytes.end(),prefix.begin(),prefix.end());
    require(found!=bytes.end(),"The repeated bottle must use the compact independent-stream encoding");
    const auto start=static_cast<std::size_t>(found-bytes.begin());
    auto malformed=bytes; malformed[start+4]=2;
    rejects([&] { multiplayer::decode(malformed.data(),malformed.size()); },"Mesh decoding accepted an invalid encoding flag");
    malformed=bytes; malformed[start+5]=0xff; malformed[start+6]=0xff;
    rejects([&] { multiplayer::decode(malformed.data(),malformed.size()); },"Mesh decoding accepted an oversized dictionary");
    std::size_t indexOffset=start+5;
    for (int stream=0;stream<3;++stream) {
        std::uint32_t count=0;
        for (int byte=0;byte<4;++byte) count|=std::uint32_t(bytes.at(indexOffset+byte))<<(byte*8);
        indexOffset+=4+count*12;
    }
    malformed=bytes; malformed.at(indexOffset)=0xff; malformed.at(indexOffset+1)=0xff;
    rejects([&] { multiplayer::decode(malformed.data(),malformed.size()); },"Mesh decoding accepted an out-of-range dictionary index");
    std::cout<<"80-bottle snapshot: "<<bytes.size()<<" bytes; raw mesh streams alone: "<<rawMeshBytes<<" bytes\n";
}
void soakingTransfers(const viewer::PlayerInventory& catalog) {
    auto owner=catalog;
    const auto wet=owner.find("bandages")->withTag("soaked_alcohol").withPartTag(0,"soaked_alcohol");
    require(owner.setItemTags(wet),"Could not apply native cloth soaking state");
    const auto torch=wet.withCrafting(wet.inventory().model,{{{0,0,0},{1,0,0,0}}}).renamed("soaked_torch");
    multiplayer::Snapshot snapshot; multiplayer::PlayerState player; player.id=1;
    player.inventoryState=multiplayer::captureInventory(owner);
    player.slot=static_cast<std::uint8_t>(viewer::craftedSlot); player.equippedCrafted=viewer::captureCraftedItem(torch);
    snapshot.players.push_back(player);
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>());
    ground.add(wet,1,{}, {0,.5f,0});
    snapshot.groundItems=multiplayer::captureGround(ground,{0,0,0});
    snapshot.liquidDrops.push_back({42,{0,1,0},.023f,"alcohol"});
    const auto decoded=roundTrip(snapshot);
    auto replica=catalog;
    require(multiplayer::applyInventory(replica,catalog,*decoded.players[0].inventoryState) &&
            replica.find("bandages")->hasTag("soaked_alcohol") && !replica.find("bandages")->custom() &&
            replica.find("bandages")->inventory().type=="medical" &&
            replica.find("bandages")->inventory().model.parts[0].tags==wet.inventory().model.parts[0].tags,
        "Native inventory soaking state must survive the wire without flattening the item definition");
    viewer::GroundItems replicaGround(std::make_shared<viewer::PhysicsWorld>(),true);
    multiplayer::applyGround(replicaGround,catalog,decoded.groundItems);
    require(replicaGround.poses()[0].entry.item.hasTag("soaked_alcohol") &&
            decoded.players[0].equippedCrafted->model.parts[0].tags==wet.inventory().model.parts[0].tags &&
            decoded.liquidDrops[0].liquidId=="alcohol",
        "Ground, equipped custom and droplet records must retain component tags and liquid identity");
    auto invalid=*decoded.players[0].inventoryState;
    for (auto& entry:invalid.items) if (entry.id=="bandages") entry.tagState->partTags.clear();
    require(!multiplayer::applyInventory(replica,catalog,invalid),"Native tag state with the wrong component count was accepted");
    auto malformed=decoded;
    malformed.players[0].equippedCrafted->model.parts[0].tags={"rag","rag"};
    rejects([&] { multiplayer::encode(malformed); },"Duplicate component tags must fail wire validation");
}
void readyAccessSnapshots(const viewer::PlayerInventory& catalog) {
    viewer::PlayerInventory owner(catalog.storage(),{}), replica(catalog.storage(),{});
    const auto& bottle = *catalog.find("molotovs_1");
    const auto vest = "body/tactical_vest/lower_right";
    require(owner.insert(bottle,1,{vest,0,0}) && owner.consume(bottle.id(),1),
            "Could not deplete a ready bottle for replication");
    multiplayer::Snapshot snapshot;
    multiplayer::PlayerState player; player.id=1;
    player.inventoryState=multiplayer::captureInventory(owner);
    snapshot.players.push_back(player);
    const auto received = *roundTrip(snapshot).players.front().inventoryState;
    require(multiplayer::applyInventory(replica,catalog,received) && replica.items().empty() &&
            replica.vacantSlots().size()==1 && replica.vacantSlots().front().placement.storage==vest,
            "An invisible reservation must survive the wire without inventing inventory");
    auto invalid=received;
    invalid.vacantSlots.push_back(invalid.vacantSlots.front());
    require(!multiplayer::applyInventory(replica,catalog,invalid) && replica.vacantSlots().size()==1,
            "Overlapping reservations must be rejected atomically");
    multiplayer::CampaignCheckpoint checkpoint;
    checkpoint.operators["operator"].inventory=received;
    auto& health = checkpoint.operators["operator"].health;
    health.addInjury({viewer::InjuryBodyPart::LeftHand, viewer::InjuryType::Bruise, .1, .6});
    require(health.takePainkiller(), "Could not prepare an active dose");
    health.advance(50, {}, false);
    health.attributes().setUpperBodyMuscleMass(2);
    require(health.takePainkiller(), "Could not stack a later dose");
    const auto saved=multiplayer::decodeCheckpoint(multiplayer::encodeCheckpoint(checkpoint));
    auto restored = saved.operators.at("operator").health;
    require(restored.painkillerDoses().size() == 2 && restored.painkillerDoses().front().hoursRemaining == 3 &&
            restored.painReliefHours() == 4 && std::abs(restored.painRelief() - .335f) < 1e-6f &&
            restored.feltPain(restored.injuries().front()) == health.feltPain(health.injuries().front()),
            "A checkpoint must preserve each dose's original strength and timer");
    restored.advance(150, {}, false);
    require(restored.painkillerDoses().size() == 1 && std::abs(restored.painRelief() - .04625f) < 1e-6f,
            "The later dose must continue independently after loading");
    require(multiplayer::applyInventory(replica,catalog,saved.operators.at("operator").inventory) &&
            replica.vacantSlots().size()==1 && !replica.allowsPickup(vest,{"",0,1,1,1},*catalog.find("pistol_rounds_1")) &&
            replica.allowsPickup(vest,{"",0,0,1,2},bottle),
            "Saved affinity must protect both cells and accept the matching supply");
}
void previousPainkillerCheckpoint() {
    // Written by the version 4 encoder with one bruise and three hours of relief remaining.
    auto save = multiplayer::decodeCheckpoint(
        "040000000000000000000000000000000000000000000000000000000000000000000100000008006f70657261746f72"
        "0000803f0000803f0000803f0000803f0000003f0000803f8988083c0000000001000040400100000001000000000000"
        "0000034444c43dcdcccc3d3333133f000000000000000000000000000000000000000000000000000000000000000000"
        "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000");
    auto& health = save.operators.at("operator").health;
    require(health.painReliefHours() == 3 && health.painRelief() == .375f && health.takePainkiller() &&
            std::abs(health.painRelief() - .575f) < 1e-6f, "Retain the old dose and allow a new dose alongside it");
    const auto updated = multiplayer::decodeCheckpoint(multiplayer::encodeCheckpoint(save));
    auto resumed = updated.operators.at("operator").health;
    resumed.advance(150, {}, true);
    require(resumed.painkillerDoses().size() == 1 && std::abs(resumed.painRelief() - .05f) < 1e-6f,
            "Re-saving must let the old dose expire on its original schedule");
}
void handOnlyShortcut(const viewer::PlayerInventory& catalog, const viewer::Item& item) {
    viewer::PlayerInventory owner(catalog.storage(),{}), replica(catalog.storage(),{});
    owner.assignPickupShortcut(item);
    require(multiplayer::applyInventory(replica,catalog,multiplayer::captureInventory(owner)) &&
            !replica.owns(item.id()) && replica.hotbar()[0]==item.id(),
        "An equipped grip outside storage must keep its shortcut on the client");
    owner.rememberGroundShortcut(item.id(),17);
    bool changed=false;
    require(multiplayer::applyInventory(replica,catalog,multiplayer::captureInventory(owner),&changed) &&
            changed && replica.shortcutGround(item.id())==17,
        "Dropping a hand-only grip must refresh the hotbar even when its key stays the same");
}
void liquidTransfers(const viewer::PlayerInventory& catalog) {
    const auto* definition=catalog.definition("gasoline_can");
    require(definition && !catalog.owns("gasoline_can"),"A world container must resolve independently of starting ownership");
    const auto can=definition->withLiquidFill(7.35f).renamed("gas_can_1");
    viewer::InventoryContents empty; empty.skills=catalog.skills(); empty.definitions=catalog.definitions();
    viewer::PlayerInventory owner(catalog.storage(),empty),replica(catalog.storage(),empty);
    const auto storage=viewer::backpackStorageReference(catalog.storage().backpack->id);
    require(owner.insert(can,0,{storage,0,0,0}),"Could not store a partially filled can");
    multiplayer::Snapshot snapshot; multiplayer::PlayerState player; player.id=1;
    player.inventoryState=multiplayer::captureInventory(owner); snapshot.players.push_back(player);
    snapshot.liquidDrops.push_back({1,{1,2,3},.023f});
    snapshot.liquidStains.push_back({{1,0,3},{0,1,0},.12f,.3f});
    const auto decoded=roundTrip(snapshot);
    require(multiplayer::applyInventory(replica,catalog,*decoded.players[0].inventoryState) &&
            replica.find(can.id())->liquidFillLitres()==7.35f &&
            decoded.liquidDrops.size()==1 && decoded.liquidDrops[0].radius==.023f &&
            decoded.liquidStains.size()==1 && decoded.liquidStains[0].opacity==.3f,
        "Container fill and current spill effects must survive the snapshot wire");
    auto malformed=*decoded.players[0].inventoryState; malformed.items[0].liquidFillLitres=21;
    require(!multiplayer::applyInventory(replica,catalog,malformed) && replica.find(can.id())->liquidFillLitres()==7.35f,
        "An overfilled snapshot must leave the last valid container state unchanged");
    viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>()),replicaGround(std::make_shared<viewer::PhysicsWorld>(),true);
    const auto id=ground.add(can,0,{}, {0,1,0});
    multiplayer::Snapshot dropped; dropped.groundItems=multiplayer::captureGround(ground,{});
    multiplayer::applyGround(replicaGround,catalog,roundTrip(dropped).groundItems);
    require(replicaGround.poses()[0].entry.item.liquidFillLitres()==7.35f &&
            std::abs(replicaGround.prop(id)->mass()-(1.2f+7.35f*.74f))<1e-5f,
        "Ground container replicas must retain the fill and its physical liquid mass");
    auto invalid=snapshot; invalid.liquidDrops.resize(129);
    rejects([&] { multiplayer::encode(invalid); },"Wire accepted unbounded liquid droplets");
    invalid=snapshot; invalid.liquidStains[0].opacity=1.1f;
    rejects([&] { multiplayer::encode(invalid); },"Wire accepted an invalid liquid stain opacity");
}
}
int main() {
    try {
        const std::filesystem::path root(VIEWER_ITEM_ROOT);
        const auto catalog=viewer::loadPlayerInventory(root);
        readyAccessSnapshots(catalog);
        previousPainkillerCheckpoint();
        carriedWeaponSnapshots(catalog, root);
        liquidTransfers(catalog);
        soakingTransfers(catalog);
        ungrippedTransfers(catalog,root);
        fullBottleBackpack(catalog);
        const auto& base=*catalog.find("broom");
        auto model=base.inventory().model;
        model.parts[0].rotation=glm::angleAxis(.35f,glm::vec3(0,0,1));
        model.parts[1].tags={"blade"};
        model.parts[1].bladeEdges.push_back({glm::vec3(.11f,-.0225f,0),glm::vec3(.11f,.0225f,0)});
        model.parts[1].thrustPoint=glm::vec3(0,.0225f,0);
        auto definition=base.inventory(); definition.meleeDamage=.35f;
        const auto custom=viewer::Item(base.id(),definition,base.gameplay(),base.tags()).withCrafting(model,
            {{{0,.45f,.015f},glm::angleAxis(.7f,glm::vec3(0,1,0))}}).renamed("crafted_broom_1");
        handOnlyShortcut(catalog,custom);
        viewer::InventoryContents empty; empty.skills=catalog.skills();
        viewer::PlayerInventory owner(catalog.storage(),empty), replicaInventory(catalog.storage(),empty);
        const auto reference=viewer::backpackStorageReference(catalog.storage().backpack->id);
        require(owner.insert(custom,0,{reference,0,0,0}),"Could not insert crafted inventory fixture");
        multiplayer::Snapshot snapshot;
        multiplayer::PlayerState player; player.id=1; player.slot=static_cast<std::uint8_t>(viewer::craftedSlot);
        player.inventoryState=multiplayer::captureInventory(owner);
        player.equippedCrafted=viewer::captureCraftedItem(custom);
        snapshot.players.push_back(player);
        snapshot.gripPreviews.push_back({{1,2,3},glm::angleAxis(.5f,glm::vec3(1,0,0))});
        const auto decoded=roundTrip(snapshot);
        require(decoded.players[0].equippedCrafted && decoded.players[0].inventoryState->items[0].crafted &&
                decoded.gripPreviews.size()==1 && decoded.gripPreviews[0].position==glm::vec3(1,2,3),
            "Wire transfer discarded the held model, inventory custom data, or ghost grip");
        require(decoded.players[0].equippedCrafted->meleeDamage==.35f &&
                decoded.players[0].equippedCrafted->model.parts[0].massKg==.12f &&
                decoded.players[0].inventoryState->items[0].crafted->model.parts[2].massKg==.40f,
            "Equipped and inventory definitions must transfer exact part masses and damage overrides");
        auto retained=snapshot; retained.players[0].slot=static_cast<std::uint8_t>(viewer::axeSlot);
        require(roundTrip(retained).players[0].equippedCrafted->id==custom.id(),
            "Switching to the axe must retain the custom equipment definition");
        auto missing=snapshot; missing.players[0].equippedCrafted.reset();
        rejects([&] { multiplayer::encode(missing); },"A selected custom slot must include its complete item definition");
        auto malformed=snapshot;
        malformed.players[0].equippedCrafted->model.parts[1].bladeEdges[0][1].y=1;
        rejects([&] { multiplayer::encode(malformed); },"An edge extending outside the part passed wire validation");
        bool changed=false;
        require(multiplayer::applyInventory(replicaInventory,catalog,*decoded.players[0].inventoryState,&changed) && changed,
            "A complete custom definition must apply to a replica inventory");
        const auto* restored=replicaInventory.find(custom.id());
        require(restored && restored->inventory().model.parts[1].tags==model.parts[1].tags &&
                decoded.players[0].equippedCrafted->model.parts[1].tags==model.parts[1].tags &&
                restored->inventory().model.parts[0].tags==model.parts[0].tags &&
                restored->inventory().model.parts[2].tags==model.parts[2].tags,
            "Only the authored cutting component may carry the blade tag through replication");
        for (const auto* part : {&restored->inventory().model.parts[1], &decoded.players[0].equippedCrafted->model.parts[1]})
            require(part->bladeEdges==model.parts[1].bladeEdges && part->thrustPoint==model.parts[1].thrustPoint,
                "Inventory and held definitions must retain the exact cutting line and point");
        require(restored && restored->crafted() && restored->prototype()==base.prototype() && restored->grips().size()==1 &&
                std::abs(glm::dot(restored->grips()[0].rotation,custom.grips()[0].rotation))>.99999f,
            "Applying an inventory lost its local grip frame");
        changed=true;
        require(multiplayer::applyInventory(replicaInventory,catalog,*decoded.players[0].inventoryState,&changed) && !changed,
            "An unchanged custom definition must not rebuild the inventory layout every snapshot");
        auto equivalent=*decoded.players[0].inventoryState;
        equivalent.items[0].crafted->grips[0].rotation=-equivalent.items[0].crafted->grips[0].rotation;
        require(multiplayer::applyInventory(replicaInventory,catalog,equivalent,&changed) && !changed,
            "Equivalent quaternion signs must not rebuild the inventory layout");
        auto edited=*decoded.players[0].inventoryState;
        edited.items[0].crafted->model.parts[1].bladeEdges[0][0].y=0;
        require(multiplayer::applyInventory(replicaInventory,catalog,edited,&changed) && changed &&
                replicaInventory.find(custom.id())->inventory().model.parts[1].bladeEdges[0][0].y==0,
            "Changing just the sharp length must update the replica");
        edited.items[0].crafted->model.parts[1].thrustPoint.reset();
        require(multiplayer::applyInventory(replicaInventory,catalog,edited,&changed) && changed &&
                !replicaInventory.find(custom.id())->inventory().model.parts[1].thrustPoint,
            "Removing only the point must update the replica");
        edited.items[0].crafted->grips[0].position.x+=.02f;
        require(multiplayer::applyInventory(replicaInventory,catalog,edited,&changed) && changed &&
                replicaInventory.find(custom.id())->grips()[0].position.x==.02f,
            "An edited grip on the same item ID must update the replica");
        auto massEdited=multiplayer::captureInventory(replicaInventory);
        auto& massParts=massEdited.items[0].crafted->model.parts;
        *massParts[0].massKg+=.01f; *massParts[2].massKg-=.01f;
        require(multiplayer::applyInventory(replicaInventory,catalog,massEdited,&changed) && changed &&
                replicaInventory.find(custom.id())->inventory().model.parts[0].massKg==massParts[0].massKg,
            "Changing only component masses on a stable item must refresh the replica's definition");
        auto damageEdited=multiplayer::captureInventory(replicaInventory);
        damageEdited.items[0].crafted->meleeDamage=0;
        require(multiplayer::applyInventory(replicaInventory,catalog,damageEdited,&changed) && changed &&
                replicaInventory.find(custom.id())->inventory().meleeDamage==0,
            "An explicit zero damage override must update and survive inventory replication");
        require(multiplayer::applyInventory(replicaInventory,catalog,damageEdited,&changed) && !changed,
            "Repeated component weights and damage overrides must not rebuild identical replica definitions");

        viewer::Weapons weapons(root/"storage/weapons",root/"inventory.toml",true);
        viewer::GroundItems ground(std::make_shared<viewer::PhysicsWorld>()), replicaGround(std::make_shared<viewer::PhysicsWorld>(),true);
        viewer::InventoryDrag drag(owner);
        viewer::CollisionWorld collision(viewer::Model{});
        require(drag.pickUp(custom.id()) && ground.drop(owner,drag,weapons,{}, {0,0,-1},collision),
            "Could not transfer a crafted item from inventory into the world");
        require(!owner.owns(custom.id()),"Dropping a crafted item duplicated ownership");
        multiplayer::Snapshot groundSnapshot; groundSnapshot.groundItems=multiplayer::captureGround(ground,{});
        const auto transferred=roundTrip(groundSnapshot);
        multiplayer::applyGround(replicaGround,catalog,transferred.groundItems);
        require(replicaGround.count()==1 && replicaGround.poses()[0].entry.item.crafted() &&
                replicaGround.poses()[0].entry.item.grips()[0].position==custom.grips()[0].position &&
                replicaGround.poses()[0].entry.item.inventory().meleeDamage==.35f &&
                replicaGround.poses()[0].entry.item.inventory().model.parts[0].massKg==.12f,
            "A ground item snapshot must retain the authored grip, component masses, damage and actual model");

        // Generated world props have no starting catalog entry.
        auto generated=viewer::captureCraftedItem(custom); generated.id="crafted_crate_1"; generated.prototype="world_crate";
        auto generatedInventory=*decoded.players[0].inventoryState;
        generatedInventory.items[0].id=generated.id; generatedInventory.items[0].prototype=generated.prototype;
        generatedInventory.items[0].crafted=generated;
        require(multiplayer::applyInventory(replicaInventory,catalog,generatedInventory),
            "A self-contained crafted world object must not require a catalog prototype");
        auto invalid=snapshot; invalid.players[0].equippedCrafted->grips[0].rotation={0,0,0,0};
        rejects([&] { multiplayer::encode(invalid); },"Wire accepted a zero custom grip orientation");
        invalid=snapshot; invalid.players[0].equippedCrafted->model.parts.resize(65);
        rejects([&] { multiplayer::encode(invalid); },"Wire accepted more than 64 custom model parts");
        invalid=snapshot; invalid.players[0].equippedCrafted->model.parts[0].center.x=std::numeric_limits<float>::quiet_NaN();
        rejects([&] { multiplayer::encode(invalid); },"Wire accepted a nonfinite custom model coordinate");
        invalid=snapshot; invalid.players[0].equippedCrafted->model.parts[0].massKg.reset();
        rejects([&] { multiplayer::encode(invalid); },"Wire accepted incomplete authored component weights");
        invalid=snapshot; invalid.players[0].equippedCrafted->model.parts[0].massKg=.5f;
        rejects([&] { multiplayer::encode(invalid); },"Wire accepted component masses disagreeing with total mass");
        invalid=snapshot; invalid.players[0].equippedCrafted->meleeDamage=1.1f;
        rejects([&] { multiplayer::encode(invalid); },"Wire accepted an out-of-range damage override");
        invalid=snapshot; invalid.gripPreviews[0].rotation={0,0,0,0};
        rejects([&] { multiplayer::encode(invalid); },"Wire accepted a nonrigid ghost grip");
        invalid=snapshot; invalid.gripPreviews.resize(33);
        rejects([&] { multiplayer::encode(invalid); },"Wire exceeded the shared 32-editor preview limit");
        auto mismatched=*decoded.players[0].inventoryState; mismatched.items[0].crafted->id="different";
        require(!multiplayer::applyInventory(replicaInventory,catalog,mismatched),"Inventory accepted a custom descriptor for another instance");
        multiplayer::Commands command; multiplayer::Command begin; begin.sequence=1; begin.crafting=true;
        begin.inventoryActions.push_back({viewer::InventoryDragActionKind::SetGripBegin,"",""}); command.commands.push_back(begin);
        const auto bytes=multiplayer::encode(command);
        require(std::get<multiplayer::Commands>(multiplayer::decode(bytes.data(),bytes.size())).commands[0].inventoryActions[0].kind==
                viewer::InventoryDragActionKind::SetGripBegin,"Wire discarded the inventory-independent Set grip action");
        std::cout<<"Crafted inventory and network checks passed\n";
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
