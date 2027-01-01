#include "../../tests/loadout_ids.hpp"
#include "starting_items.hpp"
#include "protocol.hpp"
#include "inventory_state.hpp"
#include "fragments.hpp"
#include "client/prediction.hpp"
#include "client/snapshots.hpp"
#include "server/world.hpp"
#include "crop_cover.hpp"
#include "zombie_animation.hpp"
#include "simulation_clock.hpp"
#include "binding_placement.hpp"
#include "zombie_replication_fixture.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void clearExampleLiquids(multiplayer::Scene& scene) {
    // Interaction fixtures construct their own targets and storage transfers.
    for (const auto& pose:scene.groundItems->poses())
        if (pose.entry.item.hasLiquidFill()) scene.groundItems->erase(pose.entry.id);
}
viewer::GroundItemPose groundPose(const viewer::GroundItems& items,viewer::ItemId item) {
    for (const auto& pose:items.poses()) if (pose.entry.item.id()==item) return pose;
    throw std::runtime_error("Expected ground item is missing: "+std::to_string(item));
}
template<class F> void rejects(F run, const char* message) {
    bool rejected = false;
    try { run(); } catch (const std::exception&) { rejected = true; }
    require(rejected, message);
}
void reportFire(multiplayer::Command& command) {
    if (command.left && command.slot < 4) command.firearmShot = multiplayer::FirearmShot{command.slot, {}};
    else command.firearmShot.reset();
}
multiplayer::FirearmHit headReport() {
    multiplayer::FirearmHit report;
    report.hit.zombie = 0; report.hit.headshot = true; report.hit.point = {0, 1.7f, 0};
    return report;
}
viewer::Model ground() {
    viewer::Model model;
    viewer::Primitive p;
    for (const glm::vec3 v : {glm::vec3(-100, 0, -100), {-100, 0, 100}, {100, 0, 100}, {100, 0, -100}}) {
        viewer::Vertex vertex; vertex.position = v; p.vertices.push_back(vertex);
    }
    p.indices = {0, 1, 2, 0, 2, 3}; model.primitives.push_back(p);
    viewer::DrawInstance draw; draw.name = "terrain"; model.draws.push_back(draw);
    model.boundsMin = {-100, 0, -100}; model.boundsMax = {100, 0, 100};
    return model;
}
void protocol() {
    using namespace multiplayer;
    Snapshot s; s.tick = 123;
    PlayerState player; player.id = 42; player.movement.feet = {12, 3, -4}; player.resolved = 99;
    player.movement.bodyYawDegrees = 37.f;
    player.movement.horizontalVelocity = {2.5f, -1.25f};
    player.movement.exertion = {.125f, .7f, 1.2f};
    player.movement.movementIntent = {-1, 0};
    player.movement.injuryMovement = {.8f, .6f, .7f, .6f};
    player.movement.posture = 1.375f; player.movement.stance = viewer::PlayerStance::Prone;
    player.weaponCoolingDown = true; player.holdingProp = true;
    player.weaponSwitchRemaining = 1.25f; player.weaponSwitchDuration = 3.5f;
    player.reloadRemaining = 2.25f; player.reloadDuration = 4.5f;
    player.ammoQuantities = {0, 5, 60};
    player.ammoItemIds = {1, 2, 3};
    player.inventoryPlacements.push_back({"backpack/tactical_backpack/main", 7, 0, 90});
    s.players.push_back(player);
    s.zombies.push_back({}); s.doors.push_back({3, .5f}); s.boxes.push_back({}); s.boxes.back().removed = true;
    s.grenades.push_back({7, {1, 2, 3}, {1, 0, 0, 0}});
    s.explosions.push_back({6, {4, 5, 6}, .08f});
    const auto bytes = encode(s);
    const auto copy = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
    require(copy.players[0].holdingProp, "Snapshot lost held-prop camera lock state");
    {
        auto held = s;
        auto& p = held.players.front();
        const glm::vec3 point(.15f,.03f,-.2f);
        for (const auto grip : {PlayerGrip{PlayerGrip::Space::Box, 7, point},
                                PlayerGrip{PlayerGrip::Space::GroundItem, 9000000000ull, point},
                                PlayerGrip{PlayerGrip::Space::WorldPanel, 0, player.movement.feet + point},
                                PlayerGrip{PlayerGrip::Space::World, 0, player.movement.feet + point}}) {
            p.grip = grip;
            const auto packet = encode(held);
            const auto received = std::get<Snapshot>(decode(packet.data(), packet.size())).players.front().grip;
            require(received && received->space == grip.space && received->id == grip.id &&
                    received->point == grip.point, "Lost the frame or point of a held grip");
        }
        p.grip = PlayerGrip{PlayerGrip::Space::Box, maxBoxes, point};
        rejects([&] { encode(held); }, "Invalid grip box encoded");
        p.grip = PlayerGrip{PlayerGrip::Space::WorldPanel, 1, point};
        rejects([&] { encode(held); }, "World panel encoded with a body ID");
        p.grip = PlayerGrip{PlayerGrip::Space::GroundItem, std::uint64_t(1) << 63, point};
        rejects([&] { encode(held); }, "Client-only item ID encoded in a grip");
        p.grip = PlayerGrip{PlayerGrip::Space::GroundItem, 3, {0, 0, 4.1f}};
        rejects([&] { encode(held); }, "Invalid item-local contact encoded");
        p.grip = PlayerGrip{static_cast<PlayerGrip::Space>(9), 3, point};
        rejects([&] { encode(held); }, "Invalid grip space encoded");
        p.grip = PlayerGrip{PlayerGrip::Space::Box, 0, point};
        p.holdingProp = false;
        rejects([&] { encode(held); }, "Released hand kept an anchor");
    }
    require(copy.boxes.at(0).removed, "Snapshot round trip lost retired box state");
    require(copy.players[0].movement.bodyYawDegrees == 37.f, "Snapshot lost prone collision orientation");
    require(copy.players[0].movement.posture == 1.375f, "Snapshot lost partial posture progress");
    {
        auto crossing = s;
        auto& m = crossing.players.front().movement;
        m.vault = viewer::PlayerVault{{0,.002f,4.1f},{0,2.305f,3.683f},{0,1.422f,2.533f},.5f,true};
        const auto packet = encode(crossing);
        const auto received = std::get<Snapshot>(decode(packet.data(),packet.size())).players.front().movement;
        require(received.vault && received.vault->style()==viewer::PlayerVault::Style::tailgate &&
                received.posture==m.posture, "Snapshot lost the prone tailgate crossing");
        m.vault = viewer::PlayerVault{{0,0,1},{0,1,.5f},{0,1,-.1f},.5f,true};
        rejects([&] { encode(crossing); }, "Ordinary platform climb accepted a prone pose");
        m.posture = 0;
        m.vault->caught = true;
        m.vault->hands = viewer::PlayerVault::Hands::left;
        m.vault->effort = .3f;
        m.vault->approachSpeed = 4;
        m.vault->progress = viewer::PlayerVault::hangProgress;
        m.injuryMovement.rightArm = .87f;
        const auto grab = encode(crossing);
        const auto hang = std::get<Snapshot>(decode(grab.data(),grab.size())).players.front().movement;
        require(hang.vault && hang.vault->hanging() && hang.vault->hands == viewer::PlayerVault::Hands::left &&
            hang.vault->effort == .3f && hang.vault->approachSpeed == 4 && hang.injuryMovement.rightArm == .87f,
            "Correction lost an airborne one-handed catch");
        m.vault->climb = false;
        m.vault->surface = viewer::PlayerVault::Surface::fence;
        m.vault->start.y = .65f;
        m.vault->landing.y = 0;
        const auto fence = encode(crossing);
        const auto caught = std::get<Snapshot>(decode(fence.data(),fence.size())).players.front().movement;
        require(caught.vault && caught.vault->caught && caught.vault->fence() && !caught.vault->hanging(),
                "Correction lost an in-flight fence vault");
        m.vault->surface = static_cast<viewer::PlayerVault::Surface>(90);
        rejects([&] { encode(crossing); }, "Unknown traversal surface");
        m.vault.reset();
        m.traversal.jumpBuffer = .08f;
        m.traversal.grabDelay = .12f;
        const auto queued = encode(crossing);
        const auto timers = std::get<Snapshot>(decode(queued.data(),queued.size())).players.front().movement.traversal;
        require(timers.jumpBuffer == .08f && timers.grabDelay == .12f, "Correction lost jump timing");
        m.traversal.coyote = .13f;
        rejects([&] { encode(crossing); }, "Unbounded jump grace period");
    }
    require(copy.players[0].movement.horizontalVelocity == player.movement.horizontalVelocity,
            "Snapshot lost acceleration velocity");
    require(copy.players[0].movement.exertion.stamina == .125f && copy.players[0].movement.exertion.strain == .7f &&
            copy.players[0].movement.exertion.load == 1.2f && copy.players[0].movement.movementIntent == glm::vec2(-1, 0),
            "Snapshot lost stamina, strain or movement load history");
    require(copy.players[0].movement.injuryMovement.speed == .8f &&
            copy.players[0].movement.injuryMovement.forwardAcceleration == .6f &&
            copy.players[0].movement.injuryMovement.leftAcceleration == .7f &&
            copy.players[0].movement.injuryMovement.rightAcceleration == .6f,
            "Snapshot lost directional injury movement penalties");
    for (float viewer::PlayerInjuryMovement::* member : {&viewer::PlayerInjuryMovement::speed,
             &viewer::PlayerInjuryMovement::forwardAcceleration, &viewer::PlayerInjuryMovement::leftAcceleration,
             &viewer::PlayerInjuryMovement::rightAcceleration}) {
        for (const float value : {0.f, 1.01f, std::numeric_limits<float>::quiet_NaN()}) {
            auto invalid = s; invalid.players[0].movement.injuryMovement.*member = value;
            rejects([&] { encode(invalid); }, "Invalid injury movement penalty encoded");
        }
    }
    for (const float invalidValue : {-1.f, 1.01f, std::numeric_limits<float>::quiet_NaN()}) {
        auto invalid = s; invalid.players[0].movement.exertion.stamina = invalidValue;
        rejects([&] { encode(invalid); }, "Invalid stamina encoded");
    }
    {
        auto invalid = s; invalid.players[0].movement.exertion = {.81f, 1, 0};
        rejects([&] { encode(invalid); }, "Stamina exceeding the strain-limited maximum encoded");
    }
    for (const float invalidValue : {-1.f, std::numeric_limits<float>::infinity()}) {
        auto invalid = s; invalid.players[0].movement.exertion.strain = invalidValue;
        rejects([&] { encode(invalid); }, "Invalid strain encoded");
        invalid = s; invalid.players[0].movement.exertion.load = invalidValue;
        rejects([&] { encode(invalid); }, "Invalid movement load encoded");
    }
    require(copy.tick == 123 && copy.players[0].id == 42 && copy.players[0].movement.feet.x == 12 && copy.players[0].weaponCoolingDown,
        "Snapshot round trip lost state");
    require(copy.players[0].weaponSwitchRemaining == 1.25f && copy.players[0].weaponSwitchDuration == 3.5f,
            "Snapshot lost authoritative switch progress");
    require(copy.players[0].reloadRemaining == 2.25f && copy.players[0].reloadDuration == 4.5f &&
            copy.players[0].ammoQuantities == std::vector<std::uint32_t>({0, 5, 60}) && copy.players[0].ammoItemIds == player.ammoItemIds,
            "Snapshot lost reload timing or empty ammo stacks");
    require(copy.players[0].inventoryPlacements.at(0).rotation == 90 &&
            copy.players[0].inventoryPlacements[0].storage == "backpack/tactical_backpack/main",
            "Snapshot lost authoritative storage placements");
    {
        Snapshot thin;
        GroundItemState nail;
        nail.id=1; nail.item=loadoutId("nails"); nail.prototype="nail"; nail.quantity=1;
        nail.halfExtents={.006f,.05f,.0045f};
        thin.groundItems.push_back(nail);
        const auto encoded=encode(thin);
        const auto decoded=std::get<Snapshot>(decode(encoded.data(),encoded.size()));
        require(decoded.groundItems.size()==1 && decoded.groundItems[0].halfExtents==nail.halfExtents,
            "A free unsnapped nail must retain its authored thin bounds through snapshot encoding");
        for (int axis=0;axis<3;++axis) {
            for (const float extent : {0.f,-.001f,2.001f,std::numeric_limits<float>::quiet_NaN(),
                    std::numeric_limits<float>::infinity()}) {
                auto invalid=thin; invalid.groundItems[0].halfExtents[axis]=extent;
                rejects([&] { encode(invalid); }, "Invalid ground item half extents encoded");
            }
        }
    }
    Command inventoryCommand; inventoryCommand.sequence = 1; inventoryCommand.objectHandling = true; inventoryCommand.throwHeld = true;
    inventoryCommand.preserveEquippedSlot = true;
    inventoryCommand.gripScroll = -2.5f;
    constexpr viewer::ItemId moving = (1ull << 40) + 1, target = (1ull << 48) + 1;
    inventoryCommand.inventoryActions = {
        {viewer::InventoryDragActionKind::PickUp, moving, ""},
        {viewer::InventoryDragActionKind::Rotate, moving, "", 0, 0, -1},
        viewer::InventoryDragAction::drop(moving, "body/chest_pouch/pouch", 1, 0, {viewer::InventoryDrop::Swap, target}),
        {viewer::InventoryDragActionKind::Cancel, moving, ""},
        {viewer::InventoryDragActionKind::PickUpBackpack, 0, ""},
        {viewer::InventoryDragActionKind::EquipGround, 0, ""},
        {viewer::InventoryDragActionKind::DiscardEquipped, 0, ""}};
    const auto commandBytes = encode(Commands{{inventoryCommand}});
    const auto inventoryCommands = std::get<Commands>(decode(commandBytes.data(), commandBytes.size()));
    require(inventoryCommands.commands[0].objectHandling && inventoryCommands.commands[0].throwHeld &&
            inventoryCommands.commands[0].preserveEquippedSlot &&
            inventoryCommands.commands[0].gripScroll == -2.5f &&
            inventoryCommands.commands[0].inventoryActions.size() == 7 &&
            inventoryCommands.commands[0].inventoryActions[0].item == moving &&
            inventoryCommands.commands[0].inventoryActions[1].item == moving &&
            inventoryCommands.commands[0].inventoryActions[1].turns == 3 &&
            inventoryCommands.commands[0].inventoryActions[2].item == moving &&
            inventoryCommands.commands[0].inventoryActions[2].expectedDrop.result == viewer::InventoryDrop::Swap &&
            inventoryCommands.commands[0].inventoryActions[2].expectedDrop.displaced == target &&
            inventoryCommands.commands[0].inventoryActions[2].x == 1 &&
            inventoryCommands.commands[0].inventoryActions[3].item == moving &&
            inventoryCommands.commands[0].inventoryActions[4].kind == viewer::InventoryDragActionKind::PickUpBackpack &&
            inventoryCommands.commands[0].inventoryActions[5].kind == viewer::InventoryDragActionKind::EquipGround &&
            inventoryCommands.commands[0].inventoryActions[6].kind == viewer::InventoryDragActionKind::DiscardEquipped,
            "Command lost inventory action order or values");
    const auto rejectDrag = [&](viewer::InventoryDragAction action) {
        Command invalid; invalid.sequence = 1; invalid.inventoryActions = {action};
        rejects([&] { encode(Commands{{invalid}}); }, "Invalid inventory drag encoded");
    };
    using Drop = viewer::InventoryDrop;
    rejectDrag({viewer::InventoryDragActionKind::Rotate, 0, "", 0, 0, 1});
    rejectDrag(viewer::InventoryDragAction::drop(0, "pouch", 0, 0, {Drop::Free}));
    for (viewer::InventoryDropCheck invalid : {viewer::InventoryDropCheck{}, {Drop::Free, target},
            {Drop::Swap, 0}, {Drop::Merge, moving}})
        rejectDrag(viewer::InventoryDragAction::drop(moving, "pouch", 0, 0, invalid));
    auto invalidReload = s; invalidReload.players[0].reloadRemaining = 5;
    rejects([&] { encode(invalidReload); }, "Reload progress beyond duration accepted");
    {
        Command crafting; crafting.sequence = 1; crafting.crafting = true; crafting.objectHandling = true;
        crafting.movement.yawDegrees = 0;
        crafting.interactionDirection = glm::normalize(glm::vec3(1,.2f,-.3f));
        crafting.inventoryActions = {{viewer::InventoryDragActionKind::HandGrabWorld,0,""},
            {viewer::InventoryDragActionKind::HandEndDrag,0,""}};
        const auto encoded = encode(Commands{{crafting}});
        const auto decoded = std::get<Commands>(decode(encoded.data(),encoded.size())).commands.front();
        require(decoded.crafting && decoded.interactionDirection == crafting.interactionDirection &&
                decoded.inventoryActions.size() == 2 &&
                decoded.inventoryActions[0].kind == viewer::InventoryDragActionKind::HandGrabWorld &&
                decoded.inventoryActions[1].kind == viewer::InventoryDragActionKind::HandEndDrag,
            "Commands must retain crafting mode, cursor aim and ordered persistent grip gestures");
        for (const auto direction : {glm::vec3(0),glm::vec3(2,0,0),glm::vec3(-1,0,0),
                glm::vec3(std::numeric_limits<float>::quiet_NaN(),0,0)}) {
            crafting.interactionDirection = direction;
            rejects([&] { encode(Commands{{crafting}}); }, "Invalid or backwards crafting ray encoded");
        }
        crafting.interactionDirection = glm::vec3(1,0,0); crafting.crafting = false;
        const auto handlingBytes=encode(Commands{{crafting}});
        require(std::get<Commands>(decode(handlingBytes.data(),handlingBytes.size())).commands[0].interactionDirection==crafting.interactionDirection,
            "Ordinary object handling must retain its cursor ray");
        crafting.objectHandling=false;
        rejects([&] { encode(Commands{{crafting}}); }, "A cursor ray without object handling was encoded");
        crafting.interactionDirection.reset();
        for (const float wheel : {21.f,-21.f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}) {
            crafting.gripScroll=wheel;
            rejects([&] { encode(Commands{{crafting}}); }, "Invalid grip wheel input encoded");
        }
    }
    for (const float posture : {-.01f, 2.01f, std::numeric_limits<float>::quiet_NaN(),
                                std::numeric_limits<float>::infinity()}) {
        auto invalid = s; invalid.players[0].movement.posture = posture;
        rejects([&] { encode(invalid); }, "Invalid authoritative posture encoded");
    }
    for (const float value : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
        auto invalid = s; invalid.players[0].movement.horizontalVelocity.y = value;
        rejects([&] { encode(invalid); }, "Invalid authoritative movement velocity encoded");
    }
    require(copy.grenades.at(0).id == 7 && copy.grenades[0].center.y == 2 &&
            copy.explosions.at(0).id == 6 && copy.explosions[0].age == .08f,
            "Snapshot must preserve grenade poses and explosion ages");
    auto invalidGrenade = s;
    invalidGrenade.grenades[0].rotation = {0, 0, 0, 0};
    rejects([&] { encode(invalidGrenade); }, "Invalid grenade rotation accepted");
    invalidGrenade = s; invalidGrenade.explosions[0].age = -1;
    rejects([&] { encode(invalidGrenade); }, "Negative explosion age accepted");
    for (std::size_t n = 0; n < bytes.size(); ++n)
        rejects([&] { decode(bytes.data(), n); }, "Truncated message accepted");
    auto trailing = bytes; trailing.push_back(0);
    rejects([&] { decode(trailing.data(), trailing.size()); }, "Trailing data accepted");
    auto version = bytes; version[4] = 255;
    rejects([&] { decode(version.data(), version.size()); }, "Unknown protocol accepted");
    Command c; c.sequence = 1; c.slot = 4;
    auto commands = encode(Commands{{c}});
    require(std::get<Commands>(decode(commands.data(), commands.size())).commands[0].slot == 4, "Grenade slot command round trip failed");
    c.slot = static_cast<std::uint8_t>(viewer::punchSlot);
    commands = encode(Commands{{c}});
    require(std::get<Commands>(decode(commands.data(),commands.size())).commands[0].slot==viewer::punchSlot,
            "Fists slot command round trip failed");
    c.slot = static_cast<std::uint8_t>(viewer::handlingSlot);
    commands = encode(Commands{{c}});
    require(std::get<Commands>(decode(commands.data(), commands.size())).commands[0].slot == viewer::handlingSlot,
            "Object handling skill command round trip failed");
    c.slot = static_cast<std::uint8_t>(viewer::equipmentSlotCount);
    rejects([&] { encode(Commands{{c}}); }, "Unavailable weapon slot accepted");
    c.slot = 4;
    c.movement.forward = std::numeric_limits<float>::quiet_NaN();
    rejects([&] { encode(Commands{{c}}); }, "Non-finite input accepted");
    c.movement.forward = 2;
    rejects([&] { encode(Commands{{c}}); }, "Oversized movement accepted");
    s.players.push_back(player);
    rejects([&] { encode(s); }, "Duplicate entity ID accepted");
    rejects([&] { encode(Hello{"wrong"}); }, "Invalid content hash accepted");
    s.players.pop_back(); s.zombies.resize(maxZombieUpdatesPerSnapshot + 1);
    rejects([&] { encode(s); }, "Oversized entity count accepted");
}
void bindingLineProtocol() {
    using namespace multiplayer;
    Snapshot snapshot; snapshot.tick=1;
    snapshot.bindingLines={{1,2,3},{4,5,6},{-1,.25f,0},{.125f,8,-2}};
    const auto bytes=encode(snapshot);
    require(std::get<Snapshot>(decode(bytes.data(),bytes.size())).bindingLines==snapshot.bindingLines,
        "Binding snapshots must retain complete world-space endpoint pairs exactly");
    // Locate the binding count independently of the variable campaign and body records that follow it.
    auto empty=snapshot; empty.bindingLines.clear();
    const auto cleared=encode(empty);
    const auto countOffset=std::mismatch(cleared.begin(),cleared.end(),bytes.begin(),bytes.end()).second-bytes.begin();
    require(bytes.at(countOffset)==4,"Could not locate the binding line count");
    const auto writeInteger=[](std::vector<std::uint8_t>& data,std::size_t offset,std::uint32_t value) {
        for(int byte=0;byte<4;++byte) data[offset+byte]=static_cast<std::uint8_t>(value>>(8*byte));
    };
    auto odd=snapshot; odd.bindingLines.pop_back();
    rejects([&] { encode(odd); },"An unpaired binding endpoint was encoded");
    auto malformed=bytes;
    malformed.erase(malformed.begin()+countOffset+4,malformed.begin()+countOffset+4+12);
    writeInteger(malformed,countOffset,3);
    rejects([&] { decode(malformed.data(),malformed.size()); },"An unpaired binding endpoint was decoded");
    for(const float value : {std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}) {
        auto invalid=snapshot; invalid.bindingLines[0].x=value;
        rejects([&] { encode(invalid); },"A nonfinite binding endpoint was encoded");
    }
    malformed=bytes; writeInteger(malformed,countOffset+4,0x7fc00000u);
    rejects([&] { decode(malformed.data(),malformed.size()); },"A nonfinite binding endpoint was decoded");
    auto full=empty; full.bindingLines.resize(maxBindingLineVertices,glm::vec3(0));
    const auto maximum=encode(full);
    require(std::get<Snapshot>(decode(maximum.data(),maximum.size())).bindingLines.size()==maxBindingLineVertices,
        "The bounded maximum binding geometry must round trip");
    full.bindingLines.resize(maxBindingLineVertices+2);
    rejects([&] { encode(full); },"Oversized binding geometry was encoded");
    malformed=maximum;
    malformed.insert(malformed.begin()+countOffset+4,24,0);
    writeInteger(malformed,countOffset,static_cast<std::uint32_t>(maxBindingLineVertices+2));
    rejects([&] { decode(malformed.data(),malformed.size()); },"Oversized binding geometry was decoded");
    require(std::get<Snapshot>(decode(cleared.data(),cleared.size())).bindingLines.empty(),
        "An empty binding snapshot must clear stale replicated lines");
}
void playerHealthProtocol() {
    using namespace multiplayer;
    Snapshot snapshot;
    PlayerState player; player.id = 1;
    snapshot.players.push_back(player);
    for (const float health : {0.f, .00125f, .73625f, 1.f}) {
        snapshot.players[0].health = health;
        const auto bytes = encode(snapshot);
        const auto copy = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
        require(copy.players.at(0).health == health, "Snapshot lost fractional health or a health boundary");
    }
    const auto valid = encode(snapshot);
    // Health follows header, tick, player count, ID and resolved command fields.
    constexpr std::size_t healthOffset = 9 + 8 + 4 + 4 + 8;
    for (const float health : {-0.01f, 1.01f, std::numeric_limits<float>::quiet_NaN(),
                               std::numeric_limits<float>::infinity()}) {
        snapshot.players[0].health = health;
        rejects([&] { encode(snapshot); }, "Invalid player health encoded");
        auto malformed = valid;
        std::uint32_t bits = 0;
        std::memcpy(&bits, &health, sizeof(bits));
        for (std::size_t i = 0; i < sizeof(bits); ++i)
            malformed[healthOffset + i] = static_cast<std::uint8_t>(bits >> (8 * i));
        rejects([&] { decode(malformed.data(), malformed.size()); }, "Invalid player health decoded");
    }
    const auto abrasion = [&](viewer::InjuryCause cause) {
        auto& owner = snapshot.players.front();
        owner.medical.emplace();
        owner.medical->addInjury(viewer::PlayerInjury::impact(viewer::InjuryBodyPart::Head, cause, .01f));
        owner.health = owner.medical->health();
        return encode(snapshot);
    };
    auto bird = abrasion(viewer::InjuryCause::BirdPass);
    const auto graze = abrasion(viewer::InjuryCause::ZombieGraze);
    const auto decoded = std::get<Snapshot>(decode(bird.data(), bird.size()));
    require(decoded.players[0].medical->injuries().front().cause() == viewer::InjuryCause::BirdPass &&
            bird.size() == graze.size() && bird != graze, "Equal abrasions must retain their distinct causes");
    auto causeByte = std::mismatch(bird.begin(), bird.end(), graze.begin()).first;
    *causeByte = (*causeByte & 15) | (static_cast<unsigned>(viewer::InjuryCause::DogBite) << 4);
    rejects([&] { decode(bird.data(), bird.size()); }, "A dog bite cannot produce a bird abrasion");
    *causeByte |= 0xf0;
    rejects([&] { decode(bird.data(), bird.size()); }, "Unknown injury cause decoded");
    auto oldVersion = valid; oldVersion[4] = 102;
    rejects([&] { decode(oldVersion.data(), oldVersion.size()); }, "Previous protocol accepted a health snapshot");
}
void playerAttributesProtocol() {
    using namespace multiplayer;
    Snapshot snapshot;
    PlayerState player; player.id = 1;
    player.attributes.setUpperBodyMuscleMass(1.375f);
    player.attributes.setLowerBodyMuscleMass(.625f);
    snapshot.players.push_back(player);
    for (const float eyesight : {.25f,.6875f,1.f,2.f}) {
        snapshot.players[0].attributes.setEyesight(eyesight);
        const auto bytes = encode(snapshot);
        const auto copy = std::get<Snapshot>(decode(bytes.data(),bytes.size()));
        require(copy.players[0].attributes.upperBodyMuscleMass() == 1.375f &&
                copy.players[0].attributes.lowerBodyMuscleMass() == .625f &&
                copy.players[0].attributes.eyesight() == eyesight,
                "Snapshot must retain authoritative player attributes and eyesight boundaries");
    }
    // Find a distinctive consecutive attribute record, independent of the
    // variable inventory/medical fields that precede it in the snapshot.
    const auto valid = encode(snapshot);
    const auto floatBytes = [](float value) {
        std::uint32_t bits = 0; std::memcpy(&bits,&value,sizeof(bits));
        std::array<std::uint8_t,4> result{};
        for (std::size_t i = 0; i < result.size(); ++i) result[i] = static_cast<std::uint8_t>(bits >> (i*8));
        return result;
    };
    std::vector<std::uint8_t> signature;
    signature.reserve(12);
    for (const float value : {1.375f,.625f,2.f})
        for (const auto byte : floatBytes(value)) signature.push_back(byte);
    const auto found = std::search(valid.begin(),valid.end(),signature.begin(),signature.end());
    require(found != valid.end(), "Attribute record missing from encoded snapshot");
    const auto attributeOffset = std::size_t(found-valid.begin());
    for (std::size_t attribute = 0; attribute < 3; ++attribute) {
        const float belowMinimum = attribute == 2 ? .249f : .499f;
        for (const float invalid : {-.1f,belowMinimum,2.001f,std::numeric_limits<float>::quiet_NaN(),
                                    std::numeric_limits<float>::infinity()}) {
            auto malformed = valid; const auto bytes = floatBytes(invalid);
            std::copy(bytes.begin(),bytes.end(),malformed.begin()+static_cast<std::ptrdiff_t>(attributeOffset + 4 * attribute));
            rejects([&] { decode(malformed.data(),malformed.size()); },
                    "Snapshot decoded an invalid attribute instead of rejecting it");
        }
    }
    for (const float mass : {.5f, 2.f}) {
        auto& p = snapshot.players[0];
        p.attributes.setUpperBodyMuscleMass(mass); p.attributes.setLowerBodyMuscleMass(mass);
        p.movement.exertion.stamina = mass == .5f ? 1.5f : .5f;
        const auto bytes = encode(snapshot);
        const auto copy = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
        viewer::FPSController controller; controller.restoreMovement(copy.players[0].movement);
        require(controller.maximumStamina() == p.movement.exertion.stamina,
                "Snapshot must retain muscle-dependent stamina capacity, including values above one");
        p.movement.exertion.stamina += .01f;
        rejects([&] { encode(snapshot); }, "Snapshot accepted stamina above its muscle-dependent capacity");
    }
    auto& custom = snapshot.players[0];
    custom.attributes.setUpperBodyMuscleMass(.5f); custom.attributes.setLowerBodyMuscleMass(1);
    custom.attributes.setHealth(2); custom.attributes.setHealthRegeneration(.75f);
    custom.attributes.setStamina(2); custom.attributes.setStaminaRegeneration(.02f);
    custom.attributes.setPainTolerance(.4f);
    custom.medical.emplace(); custom.medical->attributes() = custom.attributes;
    custom.medical->addInjury({viewer::InjuryBodyPart::Head, viewer::InjuryType::Bruise, .25f});
    custom.health = 1.5f; custom.movement.exertion.stamina = 2.25f;
    const auto bytes = encode(snapshot);
    const auto copy = std::get<Snapshot>(decode(bytes.data(), bytes.size())).players[0];
    const auto base = copy.attributes.baseStats();
    require(base.health == 2 && base.healthRegeneration == .75f && base.stamina == 2.25f &&
            base.staminaRegeneration == .02f && base.painTolerance == .4f && copy.medical->health() == 1.5f &&
            copy.medical->attributes().baseStats().painTolerance == .4f,
            "Snapshots must retain all base stats and share them with medical records");
    const auto customValid = encode(snapshot);
    signature.clear();
    for (const float value : {.5f,1.f,2.f,2.f,.75f,2.f,.02f,.4f})
        for (const auto byte : floatBytes(value)) signature.push_back(byte);
    const auto record = std::search(customValid.begin(), customValid.end(), signature.begin(), signature.end());
    require(record != customValid.end(), "Custom attribute record missing from snapshot");
    const auto customOffset = std::size_t(record - customValid.begin());
    for (std::size_t stat = 3; stat < 8; ++stat) {
        for (const float invalid : {-1.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
            auto malformed = customValid; const auto value = floatBytes(invalid);
            std::copy(value.begin(), value.end(), malformed.begin() + static_cast<std::ptrdiff_t>(customOffset + 4 * stat));
            rejects([&] { decode(malformed.data(), malformed.size()); }, "Invalid base stat decoded");
        }
    }
}
void fragments() {
    using namespace multiplayer;
    Snapshot snapshot; snapshot.tick = 100; snapshot.zombies.resize(maxZombieUpdatesPerSnapshot);
    for (std::size_t i = 0; i < snapshot.zombies.size(); ++i) snapshot.zombies[i].id = static_cast<std::uint32_t>(i);
    const auto bytes = encode(snapshot);
    require(bytes.size() > 16500, "Fragment test no longer covers GNS reliable-promotion threshold");
    std::vector<Fragment> parts;
    for (std::size_t offset = 0; offset < bytes.size(); offset += fragmentBytes) {
        Fragment f{1, static_cast<std::uint32_t>(bytes.size()), static_cast<std::uint16_t>(offset / fragmentBytes), {}};
        f.bytes.assign(bytes.begin() + offset, bytes.begin() + std::min(bytes.size(), offset + fragmentBytes));
        const auto wire = encode(f);
        require(wire.size() < 1100, "Fragment exceeds safe datagram payload");
        parts.push_back(std::get<Fragment>(decode(wire.data(), wire.size())));
    }
    Fragments buffer;
    require(!buffer.add(parts.back()), "Incomplete snapshot was published");
    require(!buffer.add(parts.back()), "Duplicate fragment completed a snapshot");
    std::optional<std::vector<std::uint8_t>> completed;
    for (std::size_t i = parts.size() - 1; i-- > 0;) completed = buffer.add(parts[i]);
    require(completed && *completed == bytes, "Reordered fragmented snapshot changed payload");
    require(!buffer.add(parts.front()), "Old fragmented snapshot was published twice");
    Fragments loss;
    for (std::size_t i = 1; i < parts.size(); ++i) loss.add(parts[i]);
    for (auto part : parts) { part.message = 2; completed = loss.add(part); }
    require(completed && *completed == bytes, "Lost snapshot blocked a newer complete snapshot");
    rejects([&] { auto bad = parts.front(); bad.message = 3; bad.totalBytes = maxMessageBytes + 1; loss.add(bad); },
        "Oversized fragmented message accepted");
}
void injuryPrediction() {
    using namespace multiplayer;
    const auto model = ground(); const viewer::CollisionWorld collision(model);
    viewer::FPSController server;
    require(server.spawn({0, 1.7f, 0}, collision), "Injury prediction fixture must spawn");
    viewer::PlayerHealth health;
    health.attributes().setPainTolerance(.5f);
    health.addInjury({viewer::InjuryBodyPart::RightKnee, viewer::InjuryType::Sprain, .01f, 1, .4f});
    server.setMovementHealth(health);
    server.setMovementAttributes(health.attributes());
    PlayerState state; state.id = 1; state.movement = server.movementState();
    state.attributes = health.attributes();
    const auto received = [&] {
        Snapshot snapshot; snapshot.players.push_back(state);
        const auto bytes = encode(snapshot);
        return std::get<Snapshot>(decode(bytes.data(), bytes.size())).players.at(0);
    };
    Prediction client; client.reconcile(received(), collision);
    for (int i = 0; i < 60; ++i) {
        Command command;
        command.movement.forward = i < 30 ? 1 : -1;
        command.movement.right = i < 30 ? -1 : 1;
        command.movement.yawDegrees = 37;
        command.movement.run = true;
        client.advance(command, collision);
        if (i < 35) server.update(tickSeconds, command.movement, collision);
    }
    const auto expected = client.controller().movementState();
    state.resolved = 35; state.movement = server.movementState();
    client.reconcile(received(), collision);
    const auto actual = client.controller().movementState();
    require(glm::length(actual.feet - expected.feet) < .0001f &&
            glm::length(actual.horizontalVelocity - expected.horizontalVelocity) < .0001f &&
            actual.injuryMovement.speed == expected.injuryMovement.speed &&
            actual.injuryMovement.leftAcceleration == expected.injuryMovement.leftAcceleration,
            "Reconciliation must replay injured directional movement from authoritative multipliers");
    require(client.controller().movementSpeed(true) < 4.7f && client.controller().movementSpeed(true) > 4.6f,
            "Injured client prediction must retain the server's reduced target speed");
}
void seatedExertionPrediction() {
    using namespace multiplayer;
    const auto model = ground(); const viewer::CollisionWorld collision(model);
    for (const double dayLengthSeconds : {24., 2400., 0.}) {
        viewer::FPSController server;
        server.setDayLengthSeconds(dayLengthSeconds);
        auto state = server.movementState(); state.exertion = {.2f, 1.5f, 2}; server.restoreMovement(state);
        PlayerState seated; seated.id = 1; seated.vehicle = 0; seated.seat = 0; seated.movement = state;
        Prediction client; client.setDayLengthSeconds(dayLengthSeconds); client.reconcile(seated, collision);
        for (int i = 0; i < 60; ++i) {
            client.advance({}, collision);
            if (i < 35) server.restSeated(tickSeconds);
        }
        const auto expected = client.controller().exertion();
        seated.resolved = 35; seated.movement = server.movementState();
        client.reconcile(seated, collision);
        const auto actual = client.controller().exertion();
        const float recoveredStrain = dayLengthSeconds > 0 ? static_cast<float>(1.5 - .75 / dayLengthSeconds) : 1.5f;
        require(actual.stamina == expected.stamina && actual.load == expected.load && actual.strain == expected.strain &&
                std::abs(actual.strain - recoveredStrain) < .00002f &&
                actual.stamina > .208f && actual.stamina < .209f && actual.load < 1.22f,
                "Seated reconciliation must replay stamina and calendar-based strain recovery exactly once");
    }
}
void prediction() {
    using namespace multiplayer;
    const auto model = ground(); viewer::CollisionWorld collision(model);
    viewer::FPSController server;
    require(server.spawn({0, 1.7f, 0}, collision), "Synthetic spawn failed");
    {
        Prediction live, replayed;
        PlayerState start; start.id = 1; start.movement = server.movementState();
        live.reconcile(start, collision); replayed.reconcile(start, collision);
        Command run; run.movement.forward = 1; run.movement.run = true;
        int steps = 0;
        for (int tick=0; tick<90; ++tick) {
            if (tick%3==0) replayed.reconcile(start, collision);
            live.advance(run,collision); replayed.advance(run,collision);
            require(live.controller().noises().size()==replayed.controller().noises().size(),
                    "Prediction replay consumed a fresh footstep");
            steps += int(live.controller().noises().size());
        }
        require(steps>=5, "Prediction must keep running footsteps audible");
    }
    auto exhausted = server.movementState(); exhausted.exertion.stamina = .01f;
    server.restoreMovement(exhausted);
    PlayerState state; state.id = 1; state.movement = server.movementState();
    Prediction client; client.reconcile(state, collision);
    std::vector<Command> history;
    for (int i = 0; i < 60; ++i) {
        Command c; c.movement.forward = 1; c.movement.yawDegrees = 0; c.movement.run = true;
        c.movement.jump = i == 10; c.movement.toggleProne = i == 30;
        history.push_back(client.advance(c, collision));
        if (i < 35) server.update(tickSeconds, c.movement, collision);
    }
    const auto expected = client.controller().movementState();
    state.resolved = 35; state.movement = server.movementState();
    client.reconcile(state, collision);
    const auto actual = client.controller().movementState();
    require(glm::length(actual.feet - expected.feet) < .0001f && actual.stance == expected.stance &&
        actual.verticalVelocity == expected.verticalVelocity && actual.bodyYawDegrees == expected.bodyYawDegrees &&
        actual.posture == expected.posture && actual.horizontalVelocity == expected.horizontalVelocity,
        "Reconciliation lost jump/stance/orientation state");
    require(actual.exertion.stamina == expected.exertion.stamina && actual.exertion.strain == expected.exertion.strain &&
            actual.exertion.load == expected.exertion.load && actual.movementIntent == expected.movementIntent &&
            actual.exertion.strain > 0, "Reconciliation must replay exhaustion and strain exactly once");
    require(client.outstanding() == 25, "Acknowledged inputs retained");
    require(client.commandsToSend().commands.front().sequence == 36, "Resend includes resolved inputs");
    state.resolved = 100;
    rejects([&] { client.reconcile(state, collision); }, "Future acknowledgement accepted");
    for (int i = 0; i < 40; ++i) client.advance({}, collision);
    const auto batch = client.commandsToSend();
    require(batch.commands.size() == 32 && batch.commands.front().sequence == 36 && batch.commands.back().sequence == 100,
        "Bounded resend batch omitted old input or the newest input");
    const auto wire = encode(batch);
    decode(wire.data(), wire.size());
    viewer::FPSState invalid; invalid.accumulator = -1;
    rejects([&] { server.restoreMovement(invalid); }, "Invalid movement state restored");
    Snapshots buffer;
    Snapshot a; a.tick = 10;
    require(buffer.push(a, 0) && !buffer.push(a, 1), "Stale snapshot was published");
    a.tick = 9; require(!buffer.push(a, 1), "Reordered snapshot was published");
    Command localEffect;
    localEffect.sequence = client.nextSequence();
    localEffect.left = true;
    localEffect.firearmShot = FirearmShot{0, {}, true};
    localEffect.firearmShot->muzzlePosition = glm::vec3(1, 2, 3);
    localEffect.firearmShot->aimOffsetDegrees = {.625f, -1.25f};
    localEffect.firearmShot->scope = 1;
    const auto numbered = client.advance(localEffect, collision);
    require(numbered.sequence == localEffect.sequence, "Presentation prediction used a different command number");
    const auto retry = encode(client.commandsToSend());
    const auto decoded = std::get<Commands>(decode(retry.data(), retry.size()));
    require(decoded.commands.back().firearmShot &&
            decoded.commands.back().firearmShot->scope == 1 &&
            decoded.commands.back().firearmShot->aimOffsetDegrees == glm::vec2(.625f, -1.25f),
            "Retransmitted firearm command lost its shared random aim offset");
    require(decoded.commands.back().sequence == numbered.sequence &&
            decoded.commands.back().firearmShot && decoded.commands.back().firearmShot->predictedMist &&
            decoded.commands.back().firearmShot->muzzlePosition == glm::vec3(1, 2, 3),
            "Local mist or muzzle metadata was lost from the stored/retried shot command");
}
void muscleMassPrediction() {
    using namespace multiplayer;
    const auto model = ground(); const viewer::CollisionWorld collision(model);
    for (const float mass : {.5f, 2.f}) {
        viewer::FPSController server;
        require(server.spawn({0, 1.7f, 0}, collision), "Muscle mass prediction fixture must spawn");
        PlayerState state; state.id = 1;
        state.attributes.setUpperBodyMuscleMass(mass); state.attributes.setLowerBodyMuscleMass(mass);
        server.setMovementAttributes(state.attributes);
        server.setEquipmentMassKg(20);
        auto initial = server.movementState(); initial.exertion.stamina = server.maximumStamina();
        server.restoreMovement(initial);
        state.movement = server.movementState();
        const auto received = [&] {
            Snapshot snapshot; snapshot.players.push_back(state);
            const auto bytes = encode(snapshot);
            return std::get<Snapshot>(decode(bytes.data(), bytes.size())).players.at(0);
        };
        Prediction client; client.reconcile(received(), collision);
        for (int i = 0; i < 60; ++i) {
            Command command; command.movement.forward = i < 30 ? 1 : -1;
            command.movement.yawDegrees = 0; command.movement.run = true; command.movement.jump = i == 10;
            client.advance(command, collision);
            if (i < 35) server.update(tickSeconds, command.movement, collision);
        }
        const auto expected = client.controller().movementState();
        state.resolved = 35; state.movement = server.movementState();
        client.reconcile(received(), collision);
        const auto actual = client.controller().movementState();
        require(glm::length(actual.feet - expected.feet) < .0001f &&
                actual.horizontalVelocity == expected.horizontalVelocity && actual.verticalVelocity == expected.verticalVelocity &&
                actual.exertion.stamina == expected.exertion.stamina && actual.attributes.lowerBodyMuscleMass() == mass &&
                actual.equipmentMassKg == 20,
                "Reconciliation must replay muscle-dependent and equipment-dependent movement and stamina");
        for (const float invalid : {-1.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
            auto bad = state; bad.movement.equipmentMassKg = invalid;
            Snapshot snapshot; snapshot.players.push_back(bad);
            rejects([&] { encode(snapshot); }, "Invalid equipment mass accepted by the snapshot codec");
        }
        // A correction must replace the old load before replaying pending input.
        auto unloaded = server.movementState(); unloaded.equipmentMassKg = 0;
        server.restoreMovement(unloaded);
        state.movement = unloaded;
        for (const auto& command : client.commandsToSend().commands)
            server.update(tickSeconds, command.movement, collision);
        client.reconcile(received(), collision);
        require(glm::distance(client.eye(), server.eyePosition()) < .0001f &&
                client.controller().movementState().equipmentMassKg == 0,
                "An authoritative load change must correct and replay movement with the new mass");
    }
}
void swingMovementPrediction() {
    using namespace multiplayer;
    const auto model = ground(); const viewer::CollisionWorld collision(model);
    viewer::FPSController server;
    require(server.spawn({0, 1.7f, 0}, collision), "Swing movement prediction fixture must spawn");
    auto moving = server.movementState(); moving.horizontalVelocity = {5.25f, 0};
    server.restoreMovement(moving);
    PlayerState state; state.id = 1; state.movement = server.movementState();
    Prediction client; client.reconcile(state, collision);
    for (int tick = 0; tick < 90; ++tick) {
        Command command; command.movement.right = 1; command.movement.run = true;
        command.movement.swingMovementScale = tick < 30 ? .5f : tick < 60 ? 0.f : 1.f;
        const float craftedCost = tick == 0 ? .08f : tick == 45 ? .12f : 0.f;
        client.advance(command, collision, craftedCost);
        if (tick < 20) {
            server.update(tickSeconds, command.movement, collision);
            server.spendCombatStamina(craftedCost);
        }
        if (tick == 59)
            require(glm::length(client.controller().movementState().horizontalVelocity) < 1e-5f,
                "A zero swing movement cap must stop maintained running before recovery");
    }
    const auto expected = client.controller().movementState();
    const auto retry = client.commandsToSend();
    require(retry.commands.front().movement.swingMovementScale == .5f,
        "Pending prediction inputs must retain their locally derived swing movement cap");
    const auto bytes = encode(retry);
    const auto received = std::get<Commands>(decode(bytes.data(), bytes.size()));
    require(received.commands.front().movement.swingMovementScale == 1,
        "Derived swing movement caps must remain local rather than become client-authoritative wire input");
    state.resolved = 20; state.movement = server.movementState();
    client.reconcile(state, collision);
    const auto actual = client.controller().movementState();
    require(glm::distance(actual.feet, expected.feet) < 1e-5f &&
        glm::distance(actual.horizontalVelocity, expected.horizontalVelocity) < 1e-5f &&
        actual.exertion.stamina == expected.exertion.stamina && actual.exertion.load == expected.exertion.load &&
        client.outstanding() == 70,
        "Reconciliation must replay the swing caps and charge only unacknowledged efforts exactly once");
    const auto accepted=client.commandsToSend().commands.front().sequence;
    state.resolved=accepted+client.outstanding()-1;
    state.movement=expected;
    client.reconcile(state,collision);
    require(!client.outstanding() && client.controller().exertion().stamina==expected.exertion.stamina,
            "Acknowledged efforts must leave the prediction queue without another charge");
}
void vehicleJumpPrediction() {
    using namespace multiplayer;
    const auto model = ground();
    viewer::CollisionWorld collision(model);
    viewer::VehicleLayer cars(std::make_shared<viewer::PhysicsWorld>());
    cars.add({0, viewer::vehiclePivotHeight, 0});
    collision.setVehicles(&cars);
    viewer::FPSController server;
    server.teleport({0, 2, .2f});
    server.update(.5f, {}, collision);
    require(server.grounded(), "Prediction fixture missed the roof");
    auto riding = server.movementState();
    riding.horizontalVelocity = riding.vehicleCarry = {15,-20};
    server.restoreMovement(riding);
    // The car brakes before takeoff. Replay must preserve a slide even
    // though the checkpoint no longer has the same speed as the roof.
    cars.setPose(0,cars.pose(0),{0,1,0});
    Snapshot snapshot;
    auto& state = snapshot.players.emplace_back();
    state.id = 1;
    const auto checkpoint = [&](std::uint64_t resolved) {
        state.resolved = resolved;
        state.movement = server.movementState();
        const auto bytes = encode(snapshot);
        return std::get<Snapshot>(decode(bytes.data(), bytes.size())).players.front();
    };
    Prediction client;
    client.reconcile(checkpoint(0), collision);
    client.advance({}, collision);
    server.update(tickSeconds, {}, collision);
    const auto sliding = checkpoint(1);
    const auto launch = sliding.movement.vehicleCarry;
    require(sliding.movement.grounded && glm::length(launch) > 24.8f && glm::length(launch) < 25 &&
            launch == client.controller().movementState().horizontalVelocity,
            "The server and prediction must apply the same limited grip after braking");
    Command jump;
    jump.movement.jump = true;
    jump.movement.swingMovementScale = 0;
    client.advance(jump, collision);
    server.update(tickSeconds, jump.movement, collision);
    client.reconcile(sliding, collision);
    require(!server.grounded() && server.movementState().horizontalVelocity == launch &&
            server.verticalVelocity() > server.config().jumpVelocity &&
            glm::distance(server.feet(),client.controller().feet()) < .0001f,
            "Replaying a jump from a sliding checkpoint lost vehicle momentum");
    const auto received = checkpoint(2);
    cars.setPose(0,cars.pose(0),{});
    for (int tick = 0; tick < 15; ++tick) {
        client.advance(jump, collision);
        server.update(tickSeconds, jump.movement, collision);
    }
    client.reconcile(received, collision);
    require(glm::distance(server.feet(),client.controller().feet()) < .0001f &&
            client.controller().movementState().horizontalVelocity == launch,
            "Replaying an airborne swing must preserve the takeoff velocity after the car stops");
    auto& invalid = state.movement;
    invalid.water.swimming = true;
    rejects([&] { encode(snapshot); }, "Swimming snapshot retained independent vehicle momentum");
    rejects([&] { server.restoreMovement(invalid); }, "Swimming correction retained independent vehicle momentum");
    invalid.water.swimming = false;
    invalid.vehicleCarry.y = std::numeric_limits<float>::quiet_NaN();
    rejects([&] { encode(snapshot); }, "Nonfinite vehicle momentum in snapshot");
    rejects([&] { server.restoreMovement(invalid); }, "Nonfinite vehicle momentum in correction");
}
void swimPrediction() {
    using namespace multiplayer;
    auto model = ground();
    auto water = model.draws.front();
    water.name = "water_surface_test";
    water.transform[3].y = 3;
    model.draws.push_back(water);
    viewer::CollisionWorld collision(model);
    viewer::FPSController server;
    server.teleport({0,1.5f,0});
    auto initial = server.movementState();
    initial.injuryMovement.stroke = .65f;
    server.restoreMovement(initial);
    PlayerState state; state.id = 1; state.movement = initial;
    Prediction client; client.reconcile(state,collision);
    for (int tick=0; tick<60; ++tick) {
        Command command;
        command.movement.forward = 1;
        command.pitch = -55;
        client.advance(command,collision);
        if (tick < 30) {
            command.movement.pitchDegrees = command.pitch;
            server.update(tickSeconds,command.movement,collision);
        }
    }
    const auto expected = client.controller().movementState();
    require(expected.water.swimming && expected.water.breath < viewer::PlayerWater::fullBreath &&
            client.eye().y < 2.8f, "Looking down did not initiate a dive");
    state.resolved = 30; state.movement = server.movementState();
    Snapshot snapshot; snapshot.players.push_back(state);
    const auto bytes = encode(snapshot);
    client.reconcile(std::get<Snapshot>(decode(bytes.data(),bytes.size())).players.front(),collision);
    const auto actual = client.controller().movementState();
    require(glm::distance(actual.feet,expected.feet)<1e-5f && actual.water.breath == expected.water.breath &&
            actual.injuryMovement.stroke == .65f, "Swim prediction diverged on replay");
    snapshot.players.front().movement.injuryMovement.stroke = .1f;
    rejects([&] { encode(snapshot); }, "Invalid stroke strength accepted");
    snapshot.players.front().movement = state.movement;
    snapshot.players.front().movement.water.breath = -1;
    rejects([&] { encode(snapshot); }, "Negative breath accepted");
    snapshot.players.front().movement.water = {};
    snapshot.players.front().movement.water.distress = 1;
    rejects([&] { encode(snapshot); }, "Invalid drowning timer accepted");
}
void serverDrowning(const std::filesystem::path& asset) {
    using namespace multiplayer;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options);
    scene.model = ground();
    auto water = scene.model.draws.front();
    water.name = "water_surface_test";
    water.transform[3].y = 4;
    scene.model.draws.push_back(water);
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model, std::vector<viewer::TrunkCollider>{}, scene.doors.get());
    scene.spawnEye = {0,1.7f,0};
    World world(scene);
    const auto id = world.join();
    auto& player = const_cast<ServerPlayer&>(world.players().at(id));
    auto movement = player.controller.movementState();
    movement.water.breath = 0;
    movement.water.distress = .98f;
    player.controller.restoreMovement(movement);
    for (int i=0; i<10; ++i) world.step();
    const auto bytes = encode(world.snapshot(id));
    const auto snapshot = std::get<Snapshot>(decode(bytes.data(),bytes.size()));
    const auto& state = snapshot.players.front();
    require(state.movement.water.swimming && state.movement.water.breath == 0 &&
            state.health > .89f && state.health < .91f && state.medical &&
            state.medical->injuries().size() == 1 && state.medical->injuries().front().type() == viewer::InjuryType::Hypoxia,
            "The server must apply and replicate one hypoxia injury as air runs out");
}

void leanPrediction() {
    using namespace multiplayer;
    const auto model = ground(); viewer::CollisionWorld collision(model);
    for (const bool seated : {false, true}) {
        viewer::FPSController server;
        require(server.spawn({0,1.7f,0},collision), "Lean prediction spawn failed");
        PlayerState state; state.id = 1; state.movement = server.movementState();
        if (seated) { state.vehicle = 0; state.seat = 0; }
        Prediction client; client.reconcile(state,collision);
        for (int i=0; i<18; ++i) {
            Command command; command.movement.lean = i<12 ? 1.f : -1.f;
            client.advance(command,collision);
            if (i<8) {
                if (seated) server.updateSeated(tickSeconds,command.movement,collision);
                else server.update(tickSeconds,command.movement,collision);
            }
        }
        const auto expected = client.controller().movementState();
        const auto eye = client.eye();
        state.resolved = 8; state.movement = server.movementState();
        Snapshot snapshot; snapshot.players.push_back(state);
        const auto bytes = encode(snapshot);
        client.reconcile(std::get<Snapshot>(decode(bytes.data(),bytes.size())).players.front(),collision);
        require(std::abs(client.controller().lean()-expected.lean)<1e-6f && glm::distance(client.eye(),eye)<1e-5f,
            "Lean reconciliation must replay pending inputs for walking and seats");
        const auto commands = client.commandsToSend(); const auto wire = encode(commands);
        const auto copy = std::get<Commands>(decode(wire.data(),wire.size()));
        require(copy.commands.back().movement.lean == -1, "Lean direction lost on command wire");
        auto invalid = commands; invalid.commands.front().movement.lean = 1.01f;
        rejects([&] { encode(invalid); }, "Out of range lean input encoded");
        snapshot.players.front().movement.lean = -1.01f;
        rejects([&] { encode(snapshot); }, "Out of range lean state encoded");
    }
}
void partialPosturePrediction() {
    using namespace multiplayer;
    const auto model = ground(); viewer::CollisionWorld collision(model);
    viewer::FPSController server;
    require(server.spawn({0, 1.7f, 0}, collision), "Posture prediction spawn failed");
    PlayerState state; state.id = 1; state.movement = server.movementState();
    Prediction client; client.reconcile(state, collision);
    for (int i = 0; i < 12; ++i) {
        Command command; command.movement.toggleProne = i == 0;
        client.advance(command, collision);
        if (i < 6) server.update(tickSeconds, command.movement, collision);
    }
    const auto expected = client.controller().movementState();
    require(expected.posture > 0 && expected.posture < 1,
        "Prediction fixture must reconcile during the first transition leg");
    state.resolved = 6; state.movement = server.movementState();
    Snapshot snapshot; snapshot.players.push_back(state);
    const auto bytes = encode(snapshot);
    const auto confirmed = std::get<Snapshot>(decode(bytes.data(), bytes.size())).players.front();
    client.reconcile(confirmed, collision);
    require(client.controller().movementState().posture == expected.posture &&
        glm::distance(client.eye(), expected.feet + glm::vec3(0, 1.7f - .7f * expected.posture, 0)) < 1e-5f,
        "Wire reconciliation must preserve partial posture and replay its remaining inputs");
    Command reverse; reverse.movement.toggleProne = true;
    client.advance(reverse, collision);
    require(client.controller().movementState().posture < expected.posture,
        "A reconciled transition must reverse from its current progress");
}
void predictionPresentation() {
    using namespace multiplayer;
    const auto model = ground(); viewer::CollisionWorld collision(model);
    viewer::FPSController server;
    require(server.spawn({10, 1.7f, 0}, collision), "Presentation spawn failed");
    PlayerState state; state.movement = server.movementState();
    state.movement.horizontalVelocity = {3, 0}; // Sample interpolation after reaching walking speed.
    Prediction client; client.reconcile(state, collision);
    const auto start = client.eye();
    require(client.presentedEye(0) == start && client.presentedEye(1) == start,
        "First spawn interpolated from an uninitialized position");

    Command walk; walk.movement.forward = 1; walk.movement.yawDegrees = 0;
    double accumulator = 0, elapsed = 0;
    // Uneven render intervals above 60 FPS must still follow a constant-speed
    // path, one command tick behind, including frames with no movement step.
    constexpr double step = 1.0 / 60;
    constexpr std::array<double, 3> frameSeconds{1.0 / 144, 1.0 / 100, 1.0 / 240};
    for (int frame = 0; frame < 60; ++frame) {
        const double dt = frameSeconds[frame % frameSeconds.size()];
        elapsed += dt; accumulator += dt;
        while (accumulator >= step) {
            client.advance(walk, collision);
            accumulator -= step;
        }
        const auto simulationEye = client.eye();
        const auto shown = client.presentedEye(static_cast<float>(accumulator / step));
        const float expectedX = start.x + 3.f * static_cast<float>(std::max(0.0, elapsed - step));
        require(std::abs(shown.x - expectedX) < .0001f,
            "Camera retained fixed-step movement jumps between render frames");
        require(client.eye() == simulationEye, "Sampling presentation moved the gameplay controller");
    }
    const auto beforeReplay = client.presentedEye(.25f);
    client.reconcile(state, collision); // All commands remain pending and replay.
    require(glm::distance(client.presentedEye(.25f), beforeReplay) < .0001f,
        "Reconciliation replay replaced the camera's interpolation history");

    state.resolved = client.nextSequence() - 1;
    state.movement = client.controller().movementState();
    state.movement.feet.x += .25f;
    const auto beforeEye = client.eye();
    const auto beforeCorrection = client.presentedEye(.25f);
    client.reconcile(state, collision);
    const auto visualOffset = beforeEye - client.eye();
    require(glm::distance(client.presentedEye(.25f) + visualOffset, beforeCorrection) < .0001f,
        "Small server correction jumped the interpolated camera before easing");

    const auto beforeCatchUp = client.eye();
    client.advance(walk, collision);
    const auto penultimateEye = client.eye();
    client.advance(walk, collision);
    require(glm::distance(client.presentedEye(0), penultimateEye) < .0001f &&
            client.presentedEye(1).x > beforeCatchUp.x,
        "Catch-up commands did not retain the two most recent predicted steps");
    require(client.presentedEye(-1) == client.presentedEye(0) &&
            client.presentedEye(2) == client.eye(), "Presentation extrapolated outside solved positions");

    state.resolved = client.nextSequence() - 1;
    state.movement = client.controller().movementState();
    state.movement.feet.x += 10;
    client.reconcile(state, collision);
    require(client.presentedEye(0) == client.eye(), "Large server correction interpolated through a teleport");

    client.advance(walk, collision);
    state.resolved = client.nextSequence() - 1;
    state.movement = client.controller().movementState();
    state.vehicle = 0;
    client.reconcile(state, collision);
    require(client.presentedEye(0) == client.eye(), "Entering a vehicle retained walking interpolation");
    const auto seatedEye = client.eye();
    client.advance(walk, collision);
    require(client.presentedEye(.5f) == seatedEye, "Seated input predicted walking movement");
    state.resolved = client.nextSequence() - 1;
    state.vehicle = noVehicle;
    state.movement.feet.x += .5f;
    client.reconcile(state, collision);
    require(client.presentedEye(0) == client.eye(), "Vehicle exit interpolated from the old seat position");
}
enum class Crossing { jump, run, climb, ledge };

void vaultPrediction(const std::filesystem::path& asset, Crossing crossing) {
    using namespace multiplayer;
    const bool ledge = crossing == Crossing::ledge;
    const bool climb = ledge || crossing == Crossing::climb;
    const bool running = crossing == Crossing::run;
    const float height = ledge ? 2.10f : climb ? 1.4f : .8f;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options);
    scene.model = ground();
    viewer::Primitive barrier;
    for (float z : {0.f, climb ? -2.f : -.36f}) {
        for (auto v : {glm::vec3(-2,0,z), {2,0,z}, {2,height,z}, {-2,height,z}}) {
            viewer::Vertex vertex; vertex.position = v; barrier.vertices.push_back(vertex);
        }
    }
    barrier.indices = {0,1,2, 0,2,3, 5,4,7, 5,7,6, 7,3,2, 7,2,6};
    scene.model.primitives.push_back(barrier);
    scene.model.draws.push_back({1, glm::mat4(1), "barrier"});
    scene.model.boundsMax.y = height;
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model);
    scene.spawnEye = {0,1.7f,running ? 2.5f : .6f};
    World world(scene);
    const auto id = world.join();
    // Let the server's startup input buffer expire before comparing each tick.
    for (int i = 0; i < 5; ++i) world.step();
    Prediction client;
    client.reconcile(world.snapshot(id).players.front(), *scene.collision);
    Snapshot approach, first, second, hold;
    int takeoff = 0;
    for (int tick = 1; tick <= (ledge ? 180 : 120); ++tick) {
        Command command;
        if (tick == 1 || running) {
            command.movement.forward = 1;
            command.movement.jump = !running;
            command.movement.run = running || ledge;
        }
        if (ledge && tick == 60) command.movement.jump = true;
        world.submit(id, Commands{{client.advance(command, *scene.collision)}});
        world.step();
        const auto& server = world.players().at(id).controller;
        const auto movement = server.movementState();
        if (movement.vault && !takeoff) takeoff = tick;
        const int elapsed = takeoff ? tick - takeoff : -1;
        const bool approaching = running && approach.players.empty() && movement.vaultRunUp > .35f;
        if (approaching || elapsed == 8 || elapsed == 20) {
            Snapshot state;
            state.tick = tick;
            state.players.push_back(world.snapshot(id).players.front());
            const auto packet = encode(state);
            auto received = std::get<Snapshot>(decode(packet.data(), packet.size()));
            if (approaching) {
                approach = received;
                const float distance = approach.players.front().movement.vaultRunUp;
                require(distance == movement.vaultRunUp && distance < 1, "Lost partial running approach on the wire");
                state.players.front().movement.vaultRunUp = 2;
                rejects([&] { encode(state); }, "Invalid running distance accepted");
                continue;
            }
            const auto& vault = received.players.front().movement.vault;
            require(vault && vault->climb == climb && std::abs(vault->ledge.y - height) < .001f,
                    "Authority omitted the traversal type or ledge");
            if (elapsed == 8) first = received;
            else second = received;
            auto& invalid = *state.players.front().movement.vault;
            invalid.climb = !climb;
            rejects([&] { encode(state); }, "Landing inconsistent with traversal type accepted");
            invalid.climb = climb;
            invalid.progress = 1.5f;
            rejects([&] { encode(state); }, "Invalid vault time accepted");
            invalid.progress = .3f;
            invalid.landing.x += 8;
            rejects([&] { encode(state); }, "Unbounded vault displacement accepted");
        }
        if (ledge && tick == 55) {
            Snapshot checkpoint;
            checkpoint.tick = tick;
            checkpoint.players.push_back(world.snapshot(id).players.front());
            const auto packet = encode(checkpoint);
            hold = std::get<Snapshot>(decode(packet.data(), packet.size()));
            const auto& vault = hold.players.front().movement.vault;
            require(vault && vault->hanging(), "Lost hanging state in network checkpoint");
        }
        if (ledge && tick == 64) {
            client.reconcile(hold.players.front(), *scene.collision);
            const auto path = client.controller().movementState().vault;
            require(path && path->progress > viewer::PlayerVault::hangProgress,
                    "Delayed acknowledgement swallowed the pull-up");
        }
        if (running && elapsed == 0) {
            require(!approach.players.empty(), "Automatic vault skipped the running approach");
            client.reconcile(approach.players.front(), *scene.collision);
            require(client.outstanding() == tick - approach.tick && client.controller().movementState().vault,
                    "Delayed approach checkpoint lost automatic vault");
        }
        if (elapsed == 25) {
            client.reconcile(second.players.front(), *scene.collision);
            require(client.outstanding() == 5 && client.controller().movementState().vault,
                    "Delayed acknowledgement lost the in-flight vault");
        }
        require(glm::distance(server.eyePosition(), client.eye()) < .0001f &&
                glm::distance(server.feet(), client.controller().feet()) < .0001f,
                "Predicted vault disagreed with the server");
    }
    const auto feet = client.controller().feet();
    require(!second.players.empty() && client.controller().grounded() &&
            (climb ? std::abs(feet.y - height) < .005f && feet.z < -.5f : feet.z < -.9f),
            "Predicted traversal missed its landing");
    Scene replica(options, {}, std::nullopt, SceneRole::Replica);
    Snapshots snapshots;
    snapshots.push(first, 10); snapshots.push(second, 10);
    snapshots.apply(replica, 10);
    const auto& shown = snapshots.players().front().movement;
    const auto& a = *first.players.front().movement.vault;
    const auto& b = *second.players.front().movement.vault;
    require(shown.vault && shown.vault->climb == climb && !shown.grounded && shown.vault->ledge == a.ledge &&
            std::abs(shown.vault->progress - .5f * (a.progress + b.progress)) < .0001f,
            "Buffered vault skipped interpolation or moved its hand support");

    auto missed = first;
    auto& prone = missed.players.front().movement;
    prone.vault.reset();
    prone.posture = 2;
    prone.stance = viewer::PlayerStance::Prone;
    prone.grounded = true;
    Snapshots gap;
    gap.push(missed, 10); gap.push(second, 10);
    gap.apply(replica, 10);
    const auto& resumed = gap.players().front().movement;
    viewer::FPSController body;
    body.restoreMovement(resumed);
    require(resumed.vault && resumed.posture <= 1, "Packet gap mixed prone collision into a vault");

    // The local replica has not received a box on the landing. The server
    // must independently reject the crossing and correct that prediction.
    const auto late = world.join();
    for (int i = 0; i < 5; ++i) world.step();
    viewer::CollisionWorld stale(scene.model);
    Prediction optimistic;
    optimistic.reconcile(world.snapshot(late).players.back(), stale);
    scene.collision->setBoxes(scene.boxes.get());
    scene.boxes->add({1,climb ? height + 1 : 1,climb ? -.6f : -.94f}, {.5f,1.8f,.42f});
    Command jump; jump.movement.forward = 1; jump.movement.jump = !running; jump.movement.run = running || ledge;
    for (int i = 0; i < 60 && !optimistic.controller().movementState().vault; ++i) {
        world.submit(late, Commands{{optimistic.advance(jump, stale)}});
        world.step();
    }
    require(bool(optimistic.controller().movementState().vault), "Local vault was never predicted");
    const auto denied = world.snapshot(late).players.back();
    require(denied.id == late && !denied.movement.vault &&
            (running ? denied.movement.grounded : denied.movement.verticalVelocity > 0),
            "Server approved a blocked route or jumped on a failed running approach");
    optimistic.reconcile(denied, stale);
    require(!optimistic.controller().movementState().vault && optimistic.controller().feet() == denied.movement.feet,
            "Rejected vault survived reconciliation");
}

void remotePostureInterpolation(const std::filesystem::path& asset) {
    using namespace multiplayer;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options, {}, std::nullopt, SceneRole::Replica);
    Snapshots snapshots;
    Snapshot before; before.tick = 60;
    PlayerState player; player.id = 1; player.movement.feet = {2, .002f, 0};
    player.movement.bodyYawDegrees = 175;
    player.yaw = -173;
    player.holdingProp = true;
    player.grip = PlayerGrip{PlayerGrip::Space::World, 0, {3,1,.1f}};
    player.movement.verticalVelocity = 3;
    player.pitch = -15;
    before.players.push_back(player);
    auto after = before; after.tick = 72;
    after.players.front().movement.bodyYawDegrees = -175;
    after.players.front().yaw = 157;
    after.players.front().grip->point.z = .3f;
    after.players.front().movement.verticalVelocity = -1;
    after.players.front().pitch = 35;
    after.players.front().movement.feet.x = 4;
    after.players.front().movement.posture = 2;
    after.players.front().movement.stance = viewer::PlayerStance::Prone;
    snapshots.push(before, 10); snapshots.push(after, 10);
    snapshots.apply(scene, 10); // Six-tick presentation delay selects the midpoint.
    const auto& shown = snapshots.players().front().movement;
    viewer::FPSController body; body.restoreMovement(shown);
    require(std::abs(shown.posture - 1.f) < 1e-6f &&
        glm::distance(body.eyePosition(), glm::vec3(3, 1.002f, 0)) < 1e-5f,
        "Remote presentation must interpolate posture and feet before deriving eye height");
    require(std::abs(shown.bodyYawDegrees) == 180.f && snapshots.players().front().yaw == 172.f &&
            snapshots.players().front().pitch == 10.f &&
            shown.verticalVelocity == 1.f, "Remote turn or jump ignored the presentation clock");
    require(snapshots.players().front().grip && std::abs(snapshots.players().front().grip->point.z - .2f) < .001f,
            "World grip skipped interpolation");
    after.tick = 84;
    after.players.front().movement.feet.x = 62;
    snapshots.push(after, 10.2);
    snapshots.apply(scene, 10.2);
    require(snapshots.players().front().movement.feet.x == 62, "Teleport turned into an artificial sprint");
}
void bindingPreviewMatchesDisplayedProps(const std::filesystem::path& asset) {
    using namespace multiplayer;
    Options options; options.map=asset; options.trees=options.forests=false; options.zombieCount=0;
    Scene scene(options,{},std::nullopt,SceneRole::Replica);
    viewer::DoorPanel panel;
    panel.hinge={-.5f,1,0}; panel.center={0,1,0}; panel.halfExtents={.5f,1,.04f}; panel.outward={0,0,1};
    scene.doors=std::make_unique<viewer::DoorLayer>(std::vector<viewer::DoorPanel>{panel},scene.physics);
    Snapshot before; before.tick=60;
    before.boxes.push_back({0,{0,1,0},glm::vec3(.2f)});
    before.doors.push_back({0,0});
    auto live=before; live.tick=72;
    live.boxes[0].center={1,1.2f,-.5f};
    live.boxes[0].rotation=glm::angleAxis(.8f,glm::normalize(glm::vec3(1,2,3)));
    live.doors[0].angle=.8f;
    const auto section=[](const BoxState& box) {
        return std::vector<glm::vec3>{box.center+box.rotation*glm::vec3(-.1f,0,.2f),
            box.center+box.rotation*glm::vec3(.1f,0,.2f)};
    };
    live.bindingLines=section(live.boxes[0]);
    Snapshots playback;
    playback.push(before,10); playback.apply(scene,10);
    playback.push(live,10.2); playback.apply(scene,10.2);
    const auto verify=[&](const Snapshot& snapshot) {
        const auto pose=scene.boxes->pose(0);
        require(scene.groundItems->bindingLines()==snapshot.bindingLines,
            "Binding playback must publish the current preview endpoints with its prop poses");
        require(glm::distance(pose.center,snapshot.boxes[0].center)<1e-5f &&
                std::abs(glm::dot(pose.rotation,snapshot.boxes[0].rotation))>.99999f &&
                std::abs(scene.doors->angle(0)-snapshot.doors[0].angle)<1e-5f,
            "Live binding previews must use matching box and door snapshot poses instead of delayed interpolation");
        for (const auto point:scene.groundItems->bindingLines()) {
            const auto local=glm::conjugate(pose.rotation)*(point-pose.center);
            require(std::abs(local.z-.2f)<1e-5f && std::abs(local.x)<=.20001f && std::abs(local.y)<=.20001f,
                "Every displayed binding endpoint must remain on the moving, rotated box surface");
        }
    };
    verify(live);
    playback.apply(scene,10.225); verify(live);
    auto moved=live; moved.tick=84; moved.boxes[0].center={2,1.4f,-1};
    moved.boxes[0].rotation=glm::angleAxis(-.6f,glm::normalize(glm::vec3(3,-1,2)));
    moved.doors[0].angle=1.2f; moved.bindingLines=section(moved.boxes[0]);
    moved.bindingLines.push_back(moved.boxes[0].center+moved.boxes[0].rotation*glm::vec3(-.1f,.1f,.2f));
    moved.bindingLines.push_back(moved.boxes[0].center+moved.boxes[0].rotation*glm::vec3(.1f,.1f,.2f));
    playback.push(moved,10.4); playback.apply(scene,10.4); verify(moved);
    require(!playback.push(live,10.425),"An older preview snapshot must not replace the current one");
    playback.apply(scene,10.425); verify(moved);
    auto earlyStop=moved; earlyStop.tick=87; earlyStop.boxes[0].center={2.5f,1.5f,-1.25f};
    earlyStop.bindingLines.clear();
    playback.push(earlyStop,10.45); playback.apply(scene,10.45);
    require(scene.groundItems->bindingLines().empty() &&
            glm::distance(scene.boxes->pose(0).center,moved.boxes[0].center)<1e-5f &&
            std::abs(scene.doors->angle(0)-moved.doors[0].angle)<1e-5f,
        "Closing a preview must clear its lines without rewinding props to an older buffered pose");
    auto stopped=earlyStop; stopped.tick=99; stopped.boxes[0].center={3,1.6f,-1.5f};
    stopped.doors[0].angle=.4f; stopped.bindingLines.clear();
    playback.push(stopped,10.65); playback.apply(scene,10.65);
    require(scene.groundItems->bindingLines().empty(),"Ending a binding preview must clear its displayed lines");
    require(glm::distance(scene.boxes->pose(0).center,(earlyStop.boxes[0].center+stopped.boxes[0].center)*.5f)<1e-5f &&
            std::abs(scene.doors->angle(0)-.8f)<1e-5f,
        "Ordinary box and door interpolation must resume when no binding preview is live");
}
void physicsPoses() {
    auto physics = std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer boxes(physics);
    boxes.add({0, 1, 0}, {1, 1, 1});
    const auto revision = boxes.revision();
    boxes.setPose(0, {3, 2, 1}, {1, 0, 0, 0});
    require(boxes.pose(0).center.x == 3 && boxes.revision() > revision, "Replicated box pose not published");
    viewer::DoorPanel panel; panel.hinge = {0, 1, 0}; panel.center = {.5f, 1, 0};
    panel.halfExtents = {.5f, 1, .05f}; panel.outward = {0, 0, 1};
    viewer::DoorLayer doors({panel}, physics);
    doors.setAngle(0, .7f);
    require(std::abs(doors.angle(0) - .7f) < .001f, "Replicated door angle changed sign/frame");
    const auto hit = doors.raycast({.4f, 1, 2}, {0, 0, -1}, 4);
    require(hit.has_value(), "Replicated door disappeared from collision queries");
}
viewer::ZombieLayer crowd() {
    viewer::ZombieLayer layer;
    layer.assets.emplace_back(); layer.setPerceptionStaggering(false);
    for (const auto feet : {glm::vec3(0), glm::vec3(200, 0, 0)}) {
        viewer::ZombieInstance instance;
        instance.transform = instance.restTransform = instance.restRoot = glm::translate(glm::mat4(1), feet);
        layer.instances.push_back(instance);
    }
    return layer;
}
void multiplayerPerception() {
    const auto model = ground();
    const viewer::CollisionWorld collision(model);
    auto layer = crowd();
    std::vector<viewer::ZombiePlayer> players{
        {{0, 0, -3}, 1.7f, 1.8f, 1}, {{0, 0, 10}, 1.7f, 1.8f, 2}, {{200, 0, 10}, 1.7f, 1.8f, 3}};
    viewer::SimulationClock::instance().reset();
    layer.updateBehaviorForPlayers(multiplayer::tickSeconds, players, collision, 0);
    require(layer.behaviors.contains(1), "Player two's area did not activate zombies");
    require(layer.behaviors.find(0)->targetPlayer == 2 && layer.behaviors.find(1)->targetPlayer == 3,
        "Zombie selected a nearer invisible player or ignored another player's area");
    require(std::abs(layer.instances[0].restRoot[3].z - .05f) < .0001f,
        "Multiple players advanced one zombie more than once");
    players[0].feet = {0, 0, 4};
    layer.updateBehaviorForPlayers(multiplayer::tickSeconds, players, collision, 0);
    require(layer.behaviors.find(0)->targetPlayer == 2, "Visible retained target switched unnecessarily");
    players.erase(players.begin() + 1);
    layer.updateBehaviorForPlayers(multiplayer::tickSeconds, players, collision, 0);
    require(layer.behaviors.find(0)->targetPlayer == 1, "Disconnected zombie target was retained");

    auto old = crowd(), single = crowd();
    const viewer::ZombiePlayer player{{0, 0, 10}, 1.7f, 1.8f, 7};
    for (int tick = 0; tick < 100; ++tick) {
        viewer::SimulationClock::instance().advance(multiplayer::tickSeconds);
        old.updateBehavior(multiplayer::tickSeconds, player, collision);
        single.updateBehaviorForPlayers(multiplayer::tickSeconds, {player}, collision, 0);
    }
    require(old.instances[0].restRoot == single.instances[0].restRoot &&
        old.behaviors.find(0)->state == single.behaviors.find(0)->state, "Single-player targeting behavior changed");
}
void occludedShooting() {
    viewer::Model model;
    viewer::Primitive wall;
    for (const glm::vec3 p : {glm::vec3(-5, 0, 5), {5, 0, 5}, {5, 3, 5}, {-5, 3, 5}}) {
        viewer::Vertex v; v.position = p; wall.vertices.push_back(v);
    }
    wall.indices = {0, 1, 2, 0, 2, 3}; model.primitives.push_back(wall); model.draws.push_back({});
    const viewer::CollisionWorld blocked(model), clear(viewer::Model{});
    auto layer = crowd(); layer.instances.resize(1);
    layer.instances[0].transform = layer.instances[0].restTransform = layer.instances[0].restRoot =
        glm::translate(glm::mat4(1), glm::vec3(0, 0, 10));
    layer.rebuildSpatialIndex();
    require(!layer.shootWithOcclusion({0, .9f, 0}, {0, 0, 1}, 0, blocked) && !layer.instances[0].ragdoll,
        "Server shot passed through an opaque wall");
    require(layer.shootWithOcclusion({0, .9f, 0}, {0, 0, 1}, 0, clear), "Clear server shot failed");
}
void serverCommands(const std::filesystem::path& asset) {
    using namespace multiplayer;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options);
    // Use open synthetic ground so the test asset's building layout cannot decide a shot.
    scene.model = ground();
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model, std::vector<viewer::TrunkCollider>{}, scene.doors.get());
    scene.collision->setBoxes(scene.boxes.get()); scene.spawnEye = {0, 1.7f, 0};
    scene.zombies = crowd(); scene.zombies.instances.resize(1);
    scene.zombies.assets[0].skeleton.resize(1);
    scene.zombies.assets[0].boneFrames = {glm::mat4(1), glm::mat4(1)};
    scene.zombies.assets[0].frameCount = 2; scene.zombies.assets[0].duration = 1;
    auto& zombie = scene.zombies.instances[0];
    zombie.transform = zombie.restTransform = zombie.restRoot = glm::translate(glm::mat4(1), glm::vec3(8, 0, 0));
    scene.zombies.rebuildSpatialIndex();
    // Leave 2 HP so this command/replication fixture still exercises a lethal headshot.
    for (int hit = 0; hit < 4; ++hit)
        require(scene.zombies.shoot({0, 1.7f, 0}, {1, 0, 0}), "Replication injury setup missed");
    World world(scene);
    const auto first = world.join(), second = world.join();
    Command c; c.sequence = 1; c.left = true; c.movement.yawDegrees = 0;
    c.firearmShot = FirearmShot{0, {headReport()}};
    for (int copy = 0; copy < 5; ++copy) world.submit(first, Commands{{c}});
    for (int tick = 0; tick < 30; ++tick) world.step();
    const auto& player = world.players().at(first);
    require(player.resolved == 1 && player.shots == 1 && player.weapons.equipped().loaded == 11,
        "Duplicate commands repeated a shot or consumed extra ammo");
    Command future; future.sequence = 1000;
    rejects([&] { world.submit(first, Commands{{future}}); }, "Client bypassed command budget");
    const auto snap = test_replication::readySnapshot(world, first);
    require(snap.tick == 30 && snap.players.size() == 2, "Server snapshot omitted players");
    require(snap.zombies.size() == 1 && snap.zombies[0].dead, "Server did not replicate an authoritative kill");
    const auto pose = world.nextPose(first);
    require(pose && pose->bones.size() == 1, "Kill did not produce an independent corpse pose");
    world.poseSent(first, *pose);
    require(!world.nextPose(first), "Unacknowledged pose queued duplicate transfers");
    world.submit(first, Commands{{}, snap.tick});
    require(!world.nextPose(first), "Snapshot acknowledgement released a bulk transfer");
    rejects([&] { world.acknowledgePose(first, {pose->id, pose->version + 1}); },
        "Unsent corpse pose acknowledgement accepted");
    world.acknowledgePose(first, {pose->id, pose->version});
    require(!world.nextPose(first), "Acknowledged unchanged corpse wastes bandwidth");
    auto unchanged = world.snapshot(first);
    rejects([&] { world.submit(first, Commands{{}, snap.tick + 1}); }, "Future snapshot acknowledgement accepted");
    world.leave(second); const auto third = world.join();
    require(third != second && world.snapshot(first).players.size() == 2, "Disconnect reused a stale player identity");
    test_replication::readySnapshot(world, third);
    require(world.nextPose(third).has_value(), "Late join inherited another client's pose acknowledgement");
    Snapshots playback;
    require(playback.push(snap, 0), "Initial server snapshot rejected");
    Scene client(options); client.zombies = crowd(); client.zombies.instances.resize(1);
    client.zombies.assets[0].skeleton.resize(1);
    test_replication::installSetups(playback, client, scene);
    Snapshots reordered;
    test_replication::installSetups(reordered, client, scene);
    reordered.pushPose(client, *pose, 0); // Reliable bulk and welcome/state may arrive in either order.
    require(reordered.empty() && reordered.push(snap, 0), "Early pose blocked initial world state");
    reordered.apply(client, 0);
    require(!client.zombies.instances[0].removed && client.zombies.instances[0].ragdoll,
        "Pose received before world state was discarded");
    playback.apply(client, 0);
    require(client.zombies.instances[0].removed, "Corpse rendered before its complete pose arrived");
    playback.pushPose(client, *pose, 0);
    unchanged.tick += 3;
    require(playback.push(unchanged, .05), "New essential state rejected");
    playback.apply(client, .1);
    require(client.zombies.instances[0].ragdoll && !client.zombies.instances[0].removed &&
        client.zombies.instances[0].transform == pose->transform,
        "Late-join independent corpse pose lost its root/frame");
    auto newer = *pose; ++newer.version; newer.transform[3].y += 1;
    playback.pushPose(client, newer, .1);
    playback.pushPose(client, *pose, .1);
    playback.apply(client, .2);
    require(client.zombies.instances[0].transform == newer.transform, "Old pose overwrote newer pose");

    const auto shots = player.shots;
    c.right = true; c.movement.run = true;
    c.firearm = {1, {.001f, -.002f}};
    for (c.sequence = 2; c.sequence <= 121; ++c.sequence) {
        reportFire(c);
        world.submit(first, Commands{{c}}); world.step();
    }
    require(player.shots == shots + 1 && player.weapons.equipped().loaded == 10,
        "Holding a semiautomatic trigger repeated shots");
    require(!player.held.movement.run && player.held.movement.swingMovementScale == viewer::aimingMovementScale,
        "Aiming must cap movement on the server");
    const auto packet = encode(world.snapshot(third));
    const auto aiming = std::get<Snapshot>(decode(packet.data(), packet.size()));
    const auto remote = std::find_if(aiming.players.begin(), aiming.players.end(), [first](const auto& p){return p.id == first;});
    require(remote != aiming.players.end() && remote->firearm.raise == 1 && remote->firearm.slope == c.firearm.slope,
        "Server did not publish the shooter's sight pose to another player");
    c.right = c.movement.run = false; c.firearm = {};
    c.left = false;
    world.submit(first, Commands{{c}}); world.step(); ++c.sequence;
    c.left = true;
    world.submit(first, Commands{{c}}); world.step(); ++c.sequence;
    require(player.shots == shots + 2, "Releasing and pressing the trigger did not fire again");
    c.slot = 1;
    reportFire(c);
    const auto delay = viewer::weaponSwitchTiming(player.inventory, player.weapons.equipped(), player.weapons.state(1));
    const int switchTicks = static_cast<int>(std::ceil(delay->total() / tickSeconds)) + 5;
    for (int tick = 0; tick < switchTicks; ++tick, ++c.sequence) {
        world.submit(first, Commands{{c}}); world.step();
    }
    require(player.shots == shots + 2, "Switching to an automatic weapon fired the held trigger");
    c.left = false;
    world.submit(first, Commands{{c}}); world.step(); ++c.sequence;
    c.left = true;
    const auto automaticShots = player.shots;
    for (int tick = 0; tick < 60; ++tick, ++c.sequence) {
        world.submit(first, Commands{{c}}); world.step();
    }
    require(player.shots > automaticShots + 1, "Holding an automatic trigger stopped firing");
}
void replicationViewOrdering(const std::filesystem::path& asset) {
    using namespace multiplayer;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options); World world(scene);
    const auto observer = world.join();
    const auto& player = world.players().at(observer);
    const auto eye = player.camera.position();
    const auto send = [&](std::uint64_t sequence, float yaw, glm::vec3 position) {
        Command command; command.sequence = sequence;
        ReplicationView view; view.eye = position; view.yaw = yaw;
        Commands commands; commands.commands.push_back(command); commands.view = view;
        world.submit(observer, commands);
    };
    send(2, 70, eye);
    require(player.replicationView && player.replicationView->yaw == 70 && player.lastViewSequence == 2,
            "A current camera view was not accepted with its command sequence");
    send(1, -120, eye);
    require(player.replicationView->yaw == 70 && player.lastViewSequence == 2,
            "A reordered command rewound the replication view");
    send(3, -30, eye + glm::vec3(100, 0, 0));
    require(player.replicationView->yaw == 70 && player.lastViewSequence == 2,
            "An out-of-range client camera changed server interest");
    send(4, 90, eye);
    require(player.replicationView->yaw == 90 && player.lastViewSequence == 4,
            "A rejected camera prevented the next valid view update");
}
void triggerResets(const std::filesystem::path& asset) {
    using namespace multiplayer;
    struct Reset { std::uint8_t slot; bool reload; };
    for (const auto reset : {Reset{0, true}, {1, true}, {1, false}, {2, false}}) {
        Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
        Scene scene(options);
        World world(scene); const auto id = world.join();
        const auto& player = world.players().at(id);
        for (int tick = 0; tick < 4; ++tick) world.step();
        std::uint64_t sequence = 0;
        const auto advance = [&](Command command, int ticks = 1) {
            for (int tick = 0; tick < ticks; ++tick) {
                command.sequence = ++sequence;
                reportFire(command);
                world.submit(id, Commands{{command}}); world.step();
            }
        };
        Command command; command.slot = reset.reload ? reset.slot : 0;
        const auto settleTicks = [&](std::size_t target) {
            const auto timing = viewer::weaponSwitchTiming(player.inventory, player.weapons.equipped(), player.weapons.state(target));
            return static_cast<int>(std::ceil(timing->total() / tickSeconds)) + 5;
        };
        advance(command, settleTicks(command.slot));
        command.left = true; advance(command, 90);
        const auto shots = player.shots;
        require(shots > 0, "Trigger reset fixture must fire before reloading/switching");
        command.reload = reset.reload; command.slot = reset.slot;
        const int waitTicks = reset.reload ? 600 : settleTicks(command.slot);
        advance(command);
        command.reload = false; advance(command, std::max(90, waitTicks));
        require(player.shots == shots, "Reloading/switching fired without releasing LMB");
        // A synthesized timeout release is not a physical button release.
        for (int tick = 0; tick < 20; ++tick) world.step();
        advance(command, 90);
        require(player.shots == shots, "Input timeout cleared the reload/switch release requirement");
        command.left = false; advance(command);
        command.left = true; advance(command);
        require(player.shots == shots + 1, "A fresh press after reloading/switching did not fire");
    }
}
void catchUpWeapons(const std::filesystem::path& asset) {
    using namespace multiplayer;
    for (const bool switchWeapon : {false, true}) {
        Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
        Scene scene(options); scene.model = ground();
        scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model, std::vector<viewer::TrunkCollider>{}, scene.doors.get());
        scene.collision->setBoxes(scene.boxes.get()); scene.spawnEye = {0, 1.7f, 0};
        scene.zombies = crowd(); scene.zombies.instances.resize(1);
        auto& model = scene.zombies.assets.front();
        model.skeleton.resize(1); model.boneFrames = {glm::mat4(1), glm::mat4(1)};
        model.frameCount = 2; model.duration = 1;
        auto& zombie = scene.zombies.instances.front();
        zombie.transform = zombie.restTransform = zombie.restRoot = glm::translate(glm::mat4(1), glm::vec3(8, 0, 0));
        scene.zombies.rebuildSpatialIndex();
        World world(scene); const auto id = world.join();
        Commands batch;
        for (std::uint64_t sequence = 1; sequence <= 4; ++sequence) {
            Command c; c.sequence = sequence; c.left = sequence == 1;
            c.movement.yawDegrees = sequence == 1 ? 0 : 180;
            c.reload = !switchWeapon && sequence == 2;
            c.slot = switchWeapon && sequence > 1 ? 1 : 0;
            if (c.left) c.firearmShot = FirearmShot{0, {headReport()}};
            batch.commands.push_back(c);
        }
        world.submit(id, batch); world.submit(id, batch);
        world.step();
        const auto& player = world.players().at(id);
        require(player.resolved == 2 && player.shots == 1,
            "Catch-up reload or weapon switch erased a preceding click");
        require(!zombie.ragdoll && scene.zombies.damage().injury(0) &&
                scene.zombies.damage().injury(0)->health == .8f,
                "Catch-up shot must use its original aim and apply one low-caliber headshot");
        if (!switchWeapon) {
            require(player.weaponReload.pending() && player.weapons.equipped().loaded == 11 && player.weapons.equipped().reserve == 120,
                "Catch-up reload must defer transfer after the preceding shot");
            for (int i = 0; i < 600 && player.weaponReload.pending(); ++i) world.step();
            require(player.weapons.equipped().loaded == 12 && player.weapons.equipped().reserve == 119 &&
                    player.inventory.ammoCount("pistol_rounds") == 119,
                "Catch-up reload did not consume inventory ammo");
        }
        world.step();
        require(player.shots == 1, "Catch-up replay repeated a shot");
    }
}
void queuedInputTimeout(const std::filesystem::path& asset) {
    using namespace multiplayer;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options); scene.model = ground();
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model, std::vector<viewer::TrunkCollider>{}, scene.doors.get());
    scene.collision->setBoxes(scene.boxes.get()); scene.spawnEye = {0, 1.7f, 0};
    World world(scene); const auto id = world.join();
    Commands batch;
    for (std::uint64_t sequence = 1; sequence <= 32; ++sequence) {
        Command c; c.sequence = sequence; c.movement.forward = 1; c.movement.yawDegrees = 0;
        c.movement.toggleProne = sequence == 29; c.left = sequence == 31; c.reload = sequence == 32;
        reportFire(c);
        batch.commands.push_back(c);
    }
    world.submit(id, batch);
    for (int tick = 0; tick < 12; ++tick) world.step();
    const auto beforeTimeout = world.players().at(id).controller.feet();
    for (int tick = 0; tick < 5; ++tick) world.step();
    const auto& player = world.players().at(id);
    require(world.snapshot(id).players.front().resolved == 32 && player.pending.empty(),
        "Queued timeout fixture did not drain all commands");
    require(player.shots == 1 && player.weaponReload.pending() && player.weapons.equipped().loaded == 11 && player.weapons.equipped().reserve == 120,
        "Packet timeout erased an acknowledged shot or pending reload");
    require(player.controller.movementState().proneRequested && player.controller.movementState().posture > 0 &&
            glm::distance(beforeTimeout, player.controller.feet()) > .01f,
        "Packet timeout erased acknowledged movement or a prone toggle");

    // A gap is not consumable input, even when the queue is nonempty.
    Command gap; gap.sequence = 34; gap.left = true; gap.movement.toggleProne = true;
    world.submit(id, Commands{{gap}});
    for (int tick = 0; tick < 40; ++tick) world.step(); // Timeout clears input, then the player finishes braking.
    const auto stopped = player.controller.feet();
    for (int tick = 0; tick < 30; ++tick) world.step();
    require(player.resolved == 32 && player.pending.size() == 1 && player.shots == 1 &&
            player.controller.stance() == viewer::PlayerStance::Prone &&
            glm::distance(stopped, player.controller.feet()) < .001f && player.held.movement.forward == 0,
        "Missing input did not neutralize held movement or skipped an unresolved action");
}
void serverUndergrowth(const std::filesystem::path& asset) {
    using namespace multiplayer;
    for (const bool running : {false,true}) for (const bool shrubs : {false,true}) {
        Options options; options.map=asset; options.trees=options.forests=false; options.zombieCount=0;
        Scene scene(options); scene.model=ground();
        scene.collision=std::make_unique<viewer::CollisionWorld>(scene.model,std::vector<viewer::TrunkCollider>{},scene.doors.get());
        scene.collision->setBoxes(scene.boxes.get()); scene.spawnEye={0,1.7f,0};
        viewer::TreeLayer trees;
        viewer::TreeAsset shrub; shrub.model.boundsMin={-2,0,-2}; shrub.model.boundsMax={2,1,2};
        trees.assets.push_back(shrub);
        if (shrubs && running) {
            viewer::TreeInstance instance; instance.undergrowth=viewer::UndergrowthKind::dry;
            trees.instances.push_back(instance);
        }
        scene.undergrowth=viewer::UndergrowthIndex(trees);
        if (shrubs && !running) {
            viewer::CropLayout layout;
            layout.ground = [](glm::dvec2) { return 0.f; };
            auto& field = layout.fields.emplace_back();
            field.crop = viewer::Crop::Hedge;
            auto& cell = field.cells.emplace_back();
            cell.grid = {0,0};
            cell.footprint.exterior = {{0,0},{1,0},{1,5},{0,5},{0,0}};
            viewer::setCropGameplay(std::move(layout),scene.undergrowth,nullptr);
        }
        scene.zombies=crowd(); scene.zombies.instances.resize(1);
        auto& model=scene.zombies.assets.front();
        model.skeleton.resize(1); model.boneFrames={glm::mat4(1),glm::mat4(1)}; model.frameCount=2; model.duration=1;
        auto& zombie=scene.zombies.instances.front();
        // Outside footstep range but inside the dry running or leafy walking
        // rustle radius, perpendicular to the zombie's view.
        // A 48 dB running step carries about 25 m and a 49 dB dry rustle about 28 m.
        const float distance = running ? 26.5f : 14.f;
        zombie.transform=zombie.restTransform=zombie.restRoot=glm::translate(glm::mat4(1),glm::vec3(distance,0,0));
        scene.zombies.rebuildSpatialIndex();
        World world(scene); const auto id=world.join();
        for(std::uint64_t tick=1;tick<=40;++tick) { // Include enough accelerated travel to trigger shrub contact.
            Command command; command.sequence=tick; command.movement.forward=1;
            command.movement.run=running; command.movement.yawDegrees=-90;
            world.submit(id,Commands{{command}}); world.step();
        }
        require((zombie.heardNoiseRevision>0)==shrubs,
                "Server hearing must come from authoritative shrub contact, independent of client audio");
    }
}
void serverObjectHandling(const std::filesystem::path& asset) {
    using namespace multiplayer;
    for (const bool grab : {false, true}) for (const bool cancel : {false, true}) {
        Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
        Scene scene(options); scene.model = ground();
        scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model);
        scene.collision->setBoxes(scene.boxes.get()); scene.spawnEye = {0, 1.7f, 1};
        World world(scene); const auto id = world.join();
        for (int i = 0; i < 5; ++i) world.step();
        std::uint64_t sequence = 0;
        const auto send = [&](bool left = false, bool throwHeld = false, bool suspended = false) {
            Command c; c.sequence = ++sequence; c.slot = static_cast<std::uint8_t>(viewer::handlingSlot);
            c.movement.yawDegrees = -90; c.pitch = 0; c.left = left; c.throwHeld = throwHeld;
            c.cancelInteraction = suspended;
            world.submit(id, Commands{{c}}); world.step();
        };
        send();
        for (int i = 0; i < 600 && world.players().at(id).weapons.slot() != viewer::handlingSlot; ++i) send();
        require(world.players().at(id).weapons.slot() == viewer::handlingSlot, "Server did not equip Object handling");
        if (grab) {
            scene.boxes->add({0, 1.7f, 0}, glm::vec3(.4f));
            send(true); send();
            require(!world.players().at(id).interaction.grabbing(), "Server must drop the grip on left release");
            send(true);
            require(world.players().at(id).interaction.heldBox() == 0, "Server must grab while left is held");
            const auto grab = world.snapshot(id).players.front().grip;
            require(grab && grab->space == PlayerGrip::Space::Box && grab->id == 0 &&
                    std::abs(grab->point.z - .2f) < .005f, "Box contact was not captured in local space");
            Command rotate; rotate.sequence = ++sequence; rotate.slot = static_cast<std::uint8_t>(viewer::handlingSlot);
            rotate.movement.yawDegrees = -90; rotate.left = rotate.right = true; rotate.drag = {100, 40};
            world.submit(id, Commands{{rotate}}); world.step();
            require(world.players().at(id).interaction.rotating() &&
                !world.players().at(id).interaction.charging() && world.snapshot(id).players[0].holdingProp,
                "Server right-drag must rotate the held prop without charging a throw");
            const auto rotated = world.snapshot(id).players.front().grip;
            require(rotated && rotated->point == grab->point, "Rotating a box moved its local contact");
            send(true);
            require(world.players().at(id).interaction.grabbing() && !world.players().at(id).interaction.rotating(),
                "Releasing right rotation must preserve the left grip");
            send(true, true); send(true);
            require(!world.players().at(id).interaction.grabbing(), "Server F tap did not drop the grip");
            require(!world.snapshot(id).players.front().grip, "Dropped box retained a hand anchor");
            send(); send(true);
            require(world.players().at(id).interaction.heldBox() == 0, "Server failed to regrab after dropping");
        }
        for (int i = 0; i < 65; ++i) send(grab, true);
        const float beforeCancel = grab ? scene.boxes->velocity(0).z : 0;
        if (cancel) send(grab, true, true);
        if (!grab) scene.boxes->add({0, 1.7f, 0}, glm::vec3(.4f));
        send(grab);
        require(!world.players().at(id).interaction.grabbing() && !world.players().at(id).interaction.charging(),
                "Server release/cancellation retained a grip or charge");
        require(cancel ? std::abs(scene.boxes->velocity(0).z - beforeCancel) < .02f : scene.boxes->velocity(0).z < -.3f,
                "Server must throw/push on release and cancel without applying a charged impulse");
        require(world.players().at(id).shots == 0, "Object handling emitted a combat shot");
    }
}
void serverCraftingGestures(const std::filesystem::path& asset) {
    using namespace multiplayer;
    using Action = viewer::InventoryDragActionKind;
    Options options; options.map=asset; options.trees=options.forests=false; options.zombieCount=0;
    Scene scene(options); clearExampleLiquids(scene); scene.model=ground();
    scene.collision=std::make_unique<viewer::CollisionWorld>(scene.model);
    scene.collision->setBoxes(scene.boxes.get()); scene.spawnEye={0,1.7f,1};
    World world(scene); const auto id=world.join();
    for (int tick=0;tick<5;++tick) world.step();
    const auto& player=world.players().at(id);
    const auto items = test::startingItems(scene.initialInventory, player.inventory);
    const auto nails = items.at("nails");
    const auto nailPoses=[&] {
        std::vector<viewer::GroundItemPose> result;
        for (const auto& pose:scene.groundItems->poses()) if (pose.entry.item.hasTag("nail")) result.push_back(pose);
        return result;
    };
    const auto target=player.camera.position()+glm::vec3(.45f,0,-1);
    const auto box=scene.boxes->add(target,glm::vec3(.25f));
    std::uint64_t sequence=0;
    const auto send=[&](std::vector<viewer::InventoryDragAction> actions={},bool left=false,bool crafting=true,float scroll=0) {
        Command command; command.sequence=++sequence; command.slot=static_cast<std::uint8_t>(player.weapons.slot());
        command.movement.yawDegrees=-90; command.pitch=0; command.objectHandling=true; command.crafting=crafting;
        command.gripScroll=scroll;
        if (crafting) command.interactionDirection=glm::normalize(target-player.camera.position());
        command.left=left; command.inventoryActions=std::move(actions);
        const auto bytes=encode(Commands{{command}});
        const auto decoded=std::get<Commands>(decode(bytes.data(),bytes.size()));
        world.submit(id,decoded); world.submit(id,decoded); world.step();
    };
    send({{Action::HandGrabWorld,0,""}},true);
    require(player.interaction.heldBox()==box && player.camera.yawDegrees()==-90 && player.camera.pitchDegrees()==0,
        "Crafting must grab along the off-center cursor ray without changing the player's viewing direction");
    send({{Action::HandEndDrag,0,""}});
    require(player.interaction.grabbing() && world.snapshot(id).players.front().holdingProp,
        "A Crafting release must preserve the held item and its replicated grip");
    const auto parked=scene.boxes->pose(box).center;
    for(int tick=0;tick<20;++tick) send();
    require(glm::distance(scene.boxes->pose(box).center,parked)<.001f && player.shots==0,
        "A released crafting item must remain parked without firing or falling");
    send({{Action::HandRelease,0,""}});
    Scene replica(options,{},std::nullopt,SceneRole::Replica);
    auto inventory=replica.initialInventory;
    auto weapons=replica.initialWeapons;
    Snapshots playback;
    const auto receive=[&] {
        const auto bytes=encode(world.snapshot(id));
        require(playback.push(std::get<Snapshot>(decode(bytes.data(),bytes.size())),sequence*tickSeconds),
            "Rejected the next crafting snapshot");
    };
    const auto apply=[&](bool localIdle=true) {
        bool changed=false;
        return playback.applyOwnerInventory(replica,playback.latest().players.front(),inventory,weapons,localIdle,changed);
    };
    const auto tape=items.at("duct_tape");
    receive();
    require(apply() && inventory.owns(tape),"Missing initial crafting inventory");
    const auto length=inventory.quantity(tape);
    send({{Action::HandPickUp,tape,""}},true);
    receive();
    const auto& owner=playback.latest().players.front();
    require(owner.handInventoryActive && owner.inventoryDragging && !owner.inventoryState &&
            !apply(false) && !replica.groundItems->count(),
        "A pending local inventory move must still defer ground replacement");
    require(!apply() && inventory.placements().count(tape) && replica.groundItems->count()==1,
        "A reserved roll needs a world preview before the full layout can be applied");
    const auto preview=groundPose(*replica.groundItems,tape);
    send({},true,true,1);
    receive();
    require(!apply() && glm::distance(groundPose(*replica.groundItems,tape).body.center,preview.body.center)>.01f &&
            replica.groundItems->prop(preview.entry.id),
        "The preview must follow hand movement with the same ground ID");
    send({{Action::HandStore,0,""}});
    receive();
    require(apply() && !replica.groundItems->count() && inventory.quantity(tape)==length,
        "Returning the roll must remove its preview and keep the original quantity");
    send({{Action::HandPickUp,nails,""}});
    receive();
    require(apply() && inventory.quantity(nails)==19 && replica.groundItems->count()==1 &&
            replica.groundItems->poses().front().entry.item.hasTag("nail") &&
            !replica.groundItems->poses().front().entry.sourceStack,
        "Split nails must be visible immediately without sending the authority's return target");
    require(player.handInventory.active() && player.handInventory.remaining()==0 && player.interaction.heldProp() &&
            player.inventory.quantity(nails)==19 && scene.groundItems->count()==1 &&
            [&] {
                const auto snapshot=world.snapshot(id);
                return std::count_if(snapshot.groundItems.begin(),snapshot.groundItems.end(),[](const auto& entry) {
                    return entry.prototype=="nail";
                })==1;
            }(),
        "Leaving a Crafting drawer must immediately publish one held physical nail despite duplicate commands");
    const auto heldItem = world.snapshot(id).players.front().grip;
    require(heldItem && heldItem->space == PlayerGrip::Space::GroundItem &&
            heldItem->id == scene.groundItems->poses().front().entry.id, "Held item lost its stable ID");
    send({{Action::HandEndDrag,0,""}});
    require(!player.handInventory.active() && player.inventory.quantity(nails)==19 && scene.groundItems->count()==1 &&
            nailPoses().at(0).entry.quantity==1 && nailPoses().at(0).entry.item.id()!=nails,
        "A completed Crafting nail gesture must publish one physical nail and preserve the remaining stack");
    send({{Action::HandPickUp,nails,""}});
    require(player.handInventory.active() && player.handInventory.remaining()==0 && scene.groundItems->count()==2,
        "A second Crafting nail must become physical in the first authoritative update");
    send({{Action::HandStore,0,""}});
    require(!player.handInventory.active() && !player.interaction.grabbing() &&
            player.inventory.quantity(nails)==19 && scene.groundItems->count()==1,
        "Returning an immediate Crafting preview to a drawer must restore exactly one nail");
    send({{Action::HandPickUp,nails,""}});
    send({},false,false);
    require(!player.handInventory.active() && player.inventory.quantity(nails)==18 && scene.groundItems->count()==2,
        "Closing Crafting must commit its immediate nail preview exactly once");
    const auto completed=nailPoses();
    for(int tick=0;tick<20;++tick) send({},false,false);
    const auto settled=nailPoses();
    require(settled.size()==completed.size(),"Settling must preserve every completed nail");
    for(std::size_t index=0;index<completed.size();++index)
        require(completed[index].entry.quantity==1 && settled[index].entry.quantity==1 &&
                glm::distance(completed[index].body.center,settled[index].body.center)<.001f,
            "Nails completed after Crafting closes must remain parked with single-item quantities");
    send({{Action::HandPickUp,nails,""},{Action::HandEndDrag,0,""}});
    require(!player.handInventory.active() && player.interaction.grabbing() &&
            player.inventory.quantity(nails)==17 && scene.groundItems->count()==3,
        "Leaving a drawer and releasing in one command must create and park exactly one physical nail");
}
void serverBindingSnapshots(const std::filesystem::path& asset) {
    using namespace multiplayer;
    Options options; options.map=asset; options.trees=options.forests=false; options.zombieCount=0;
    Scene scene(options); scene.model=ground();
    scene.collision=std::make_unique<viewer::CollisionWorld>(scene.model);
    scene.collision->setBoxes(scene.boxes.get()); scene.spawnEye={0,1.7f,1};
    World world(scene); const auto id=world.join();
    const glm::vec3 center{0,1.4f,0};
    const auto toolId=scene.groundItems->add(*scene.initialInventory.find(loadoutId("duct_tape")),10000,std::nullopt,center);
    const auto tool=*scene.groundItems->prop(toolId);
    scene.boxes->add(center+glm::vec3(-.07f,0,0),glm::vec3(.1f));
    scene.boxes->add(center+glm::vec3(.07f,0,0),glm::vec3(.1f));
    auto& controller=scene.groundItems->bindings();
    controller.update(tool,world.players().at(id).camera);
    const auto source=scene.groundItems->bindingLines();
    require(!source.empty() && source.size()%2==0,
        "The binding controller fixture must intersect the nearby physical parts");
    const auto snapshot=world.snapshot(id);
    require(snapshot.bindingLines==source,"Server snapshots must include the actual controller's binding intersections");
    const auto bytes=encode(snapshot);
    const auto decoded=std::get<Snapshot>(decode(bytes.data(),bytes.size()));
    auto replicaPhysics=std::make_shared<viewer::PhysicsWorld>();
    viewer::GroundItems replica(replicaPhysics,true);
    replica.setBindingLines(decoded.bindingLines);
    require(replica.bindingLines()==source,"A replicated binding preview must preserve the server's world-space intersections");
    controller.cancel(tool);
    const auto cleared=world.snapshot(id);
    replica.setBindingLines(cleared.bindingLines);
    require(cleared.bindingLines.empty() && replica.bindingLines().empty(),
        "Cancelling an authoritative binding preview must clear its replica's lines");

    const auto eye=world.players().at(id).camera.position();
    const std::vector<glm::vec3> visible={eye,eye+glm::vec3(.2f,0,0),
        eye-glm::vec3(90,0,0),eye+glm::vec3(90,0,0)};
    auto fixtures=visible;
    fixtures.push_back(eye+glm::vec3(1000,0,0)); fixtures.push_back(eye+glm::vec3(1001,0,0));
    scene.groundItems->setBindingLines(std::move(fixtures));
    require(world.snapshot(id).bindingLines==visible,
        "Binding snapshot interest must preserve nearby complete segments and long segments crossing the observer");
}
void serverAutomaticObjectThrows(const std::filesystem::path& asset) {
    using namespace multiplayer;
    for (const bool grab : {false, true}) {
        Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
        Scene scene(options); scene.model = ground();
        scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model);
        scene.collision->setBoxes(scene.boxes.get()); scene.spawnEye = {0, 1.7f, 1};
        World world(scene); const auto id = world.join();
        for (int i = 0; i < 5; ++i) world.step();
        Command c; c.slot = static_cast<std::uint8_t>(viewer::handlingSlot);
        c.movement.yawDegrees = -90;
        const auto send = [&](bool throwHeld = false) {
            ++c.sequence; c.left = grab; c.throwHeld = throwHeld;
            world.submit(id, Commands{{c}}); world.step();
        };
        send();
        for (int i = 0; i < 600 && world.players().at(id).weapons.slot() != viewer::handlingSlot; ++i) send();
        if (grab) {
            scene.boxes->add({0, 1.7f, 0}, glm::vec3(.4f));
            c.left = false; ++c.sequence; world.submit(id, Commands{{c}}); world.step();
            send();
            require(world.players().at(id).interaction.grabbing(), "Server automatic throw fixture must grab");
        }
        for (int i = 0; i < 120; ++i) send(true);
        require(world.players().at(id).interaction.charging(), "Server object charge must last two seconds");
        if (!grab) scene.boxes->add({0, 1.7f, 0}, glm::vec3(.4f));
        send(true);
        require(!world.players().at(id).interaction.charging() && !world.players().at(id).interaction.grabbing() &&
                scene.boxes->velocity(0).z < -.7f,
                "Server must throw or push at full momentum automatically after two seconds");
        for (int i = 0; i < 10; ++i) send(true);
        const float speedBeforeRelease = scene.boxes->velocity(0).z;
        send();
        require(!world.players().at(id).interaction.charging() &&
                std::abs(scene.boxes->velocity(0).z - speedBeforeRelease) < .02f,
                "Holding then releasing must not repeat the automatic server throw");
    }
}

void temporaryObjectHandling(const std::filesystem::path& asset) {
    using namespace multiplayer;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options); scene.model = ground();
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model);
    scene.collision->setBoxes(scene.boxes.get()); scene.spawnEye = {0, 1.7f, 1};
    World world(scene); const auto id = world.join();
    for (int i = 0; i < 5; ++i) world.step();
    scene.boxes->add({0, 1.7f, 0}, glm::vec3(.4f));
    Command c; c.sequence = 1; c.objectHandling = true; c.left = true; c.movement.yawDegrees = -90;
    const auto loaded = world.players().at(id).weapons.equipped().loaded;
    world.submit(id, Commands{{c}}); world.step();
    require(world.players().at(id).interaction.heldBox() == 0 && world.players().at(id).weapons.slot() == 0,
            "Temporary handling must grab while preserving the equipped firearm");
    ++c.sequence; c.objectHandling = false; c.firearmShot = FirearmShot{0, {}};
    world.submit(id, Commands{{c}}); world.step();
    require(!world.players().at(id).interaction.grabbing() && world.players().at(id).shots == 0 &&
            world.players().at(id).weapons.equipped().loaded == loaded,
            "Ending temporary handling with held left input must drop without firing or consuming ammunition");
    ++c.sequence; c.left = false; c.firearmShot.reset(); world.submit(id, Commands{{c}}); world.step();
    ++c.sequence; c.left = true; c.firearmShot = FirearmShot{0, {}}; world.submit(id, Commands{{c}}); world.step();
    require(world.players().at(id).shots == 1, "A fresh click after temporary handling must restore combat");
}
void serverChargedGrenades(const std::filesystem::path& asset) {
    using namespace multiplayer;
    for (const int holdTicks : {1, 60, 120}) {
        Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
        Scene scene(options); scene.model = ground();
        scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model);
        scene.spawnEye = {0, 1.7f, 0};
        World world(scene);
        const auto id = world.join();
        Command c; c.slot = 4;
        const auto send = [&](bool right, bool cancel = false) {
            ++c.sequence; c.right = right; c.cancelInteraction = cancel;
            world.submit(id, Commands{{c}}); world.step();
        };
        send(false);
        for (int i = 0; i < 5; ++i) world.step(); // Drain the initial jitter buffer.
        for (int i = 0; i < 600; ++i) {
            send(false);
            if (world.players().at(id).weapons.slot() == 4) break;
        }
        require(world.players().at(id).weapons.slot() == 4, "Charge fixture must equip grenades");
        // Closing a menu and releasing in the same packet must cancel, not throw.
        send(true); send(false, true);
        require(world.players().at(id).shots == 0, "Menu cancellation must discard server grenade charge");
        send(true);
        for (int i = 1; i < holdTicks; ++i) send(true);
        require(world.players().at(id).shots == 0, "Server must preserve grenade ammo until release or charge cap");
        if (holdTicks == 120) send(true); // Two seconds after the first press.
        else send(false);
        require(world.players().at(id).shots == 1 && world.snapshot(id).grenades.size() == 1,
                "Server secondary input must spawn exactly one physical grenade");
        const float expected = holdTicks == 1 ? 0.f : holdTicks / 120.f;
        require(std::abs(world.players().at(id).weapons.grenadeThrowPower() - expected) < .0001f,
                "Server must apply tap, partial and maximum charge power");
        for (int i = 0; i < 300; ++i) send(holdTicks == 120);
        require(world.players().at(id).shots == 1, "Held secondary must not repeat after automatic reload");
        send(false);
        require(world.players().at(id).shots == 1, "Release after maximum charge must not throw twice");
        // A lost input stream also cancels rather than converting to a release.
        send(true);
        for (int i = 0; i < 130; ++i) world.step();
        require(world.players().at(id).shots == 1, "Input timeout must cancel grenade charge");
    }
}

void serverMolotov(const std::filesystem::path& asset, bool hitZombie = false) {
    using namespace multiplayer;
    Options options; options.map=asset; options.trees=options.forests=false; options.zombieCount=0;
    Scene scene(options); scene.model=ground();
    scene.collision=std::make_unique<viewer::CollisionWorld>(scene.model);
    scene.spawnEye={0,1.7f,0};
    World world(scene); const auto id=world.join();
    Command command; command.sequence=1; command.slot=5;
    world.submit(id,Commands{{command}});
    for (int i=0; i<8; ++i) world.step();
    for (int i=0; i<1200 && world.players().at(id).weaponSwitch.pending(); ++i) world.step();
    require(world.players().at(id).weapons.slot()==5,"Server could not equip a molotov");
    const auto spent = world.players().at(id).weapons.equipped().itemId;
    const auto carriedMass = world.players().at(id).inventory.carriedMassKg();
    command.sequence=2; command.left=true;
    world.submit(id,Commands{{command}}); world.step();
    auto state=world.snapshot(id);
    require(state.grenades.size()==1 && state.grenades[0].kind==viewer::GrenadeKind::molotov &&
            state.players[0].loaded==1 && state.players[0].reserve==1 && state.players[0].reloadRemaining>0,
            "The server must launch one bottle and start retrieving another");
    const auto& inventory = world.players().at(id).inventory;
    require(!inventory.owns(spent) && inventory.find(state.players[0].equippedItem)->liquidFillLitres()==.75f &&
            std::abs(carriedMass - inventory.carriedMassKg() - .8f) < .0001f,
            "The server must spend the thrown bottle's entire mass and preserve the next bottle's fuel");
    if (hitZombie) {
        scene.zombies.setPerceptionEnabled(false);
        scene.zombies.assets.emplace_back();
        auto& actor = scene.zombies.instances.emplace_back();
        actor.transform = actor.restRoot = actor.restTransform = glm::translate(glm::mat4(1),glm::vec3(0,0,-1));
    }
    for (int i=0; i<180 && state.molotovImpacts.empty(); ++i) { world.step(); state=world.snapshot(id); }
    require(state.grenades.empty() && state.molotovImpacts.size()==1 && state.explosions.empty(),
        "Server did not publish exactly one molotov impact without an HE explosion");
    if (hitZombie) require(state.molotovImpacts[0].position.y>1.4f && state.molotovImpacts[0].position.z>-1.1f,
        "Server bottle passed through the zombie and hit the ground instead");
    const auto bytes=encode(state);
    const auto copy=std::get<Snapshot>(decode(bytes.data(),bytes.size()));
    require(copy.molotovImpacts.size()==1 && copy.molotovImpacts[0].direction==state.molotovImpacts[0].direction,
        "Molotov impact wire round trip lost its incoming cone direction");
    auto invalid=state; invalid.molotovImpacts[0].age=11;
    rejects([&] { encode(invalid); },"Expired molotov impact was accepted");
    invalid=state; invalid.molotovImpacts[0].direction={0,0,0};
    rejects([&] { encode(invalid); },"Molotov cone with no direction was accepted");
    invalid=state; invalid.molotovImpacts.push_back(invalid.molotovImpacts[0]);
    rejects([&] { encode(invalid); },"Duplicate molotov impact ID was accepted");
    invalid=state; invalid.grenades={{1,{0,1,0},{1,0,0,0},static_cast<viewer::GrenadeKind>(2)}};
    rejects([&] { encode(invalid); },"Unknown thrown grenade kind was accepted");
    Scene client(options,{},std::nullopt,SceneRole::Replica);
    client.model=ground(); client.collision=std::make_unique<viewer::CollisionWorld>(client.model);
    if (hitZombie) {
        client.zombies.assets = scene.zombies.assets;
        client.zombies.instances = scene.zombies.instances;
    }
    Snapshots snapshots;
    require(snapshots.push(copy,100),"Molotov snapshot was rejected");
    snapshots.apply(client,100);
    require(snapshots.fireEffects().hasEffects(100),"Client failed to raycast the molotov impact into ground fire");
    snapshots.apply(client,111);
    require(!snapshots.fireEffects().hasEffects(111),"Client fire did not expire during a server stall");
}

void serverGrenades(const std::filesystem::path& asset) {
    using namespace multiplayer;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options); scene.model = ground();
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model);
    scene.spawnEye = {0, 1.7f, 0};
    World world(scene);
    const auto id = world.join();
    Command throwInput; throwInput.sequence = 1; throwInput.slot = 4;
    world.submit(id, Commands{{throwInput}});
    for (int i = 0; i < 5; ++i) world.step();
    auto state = world.snapshot(id);
    require(state.players[0].slot == 0 && state.players[0].weaponSwitchRemaining > 0 && state.grenades.empty(),
            "Weapon change must publish timed progress before equipping a grenade");
    for (int i = 0; i < 600 && world.players().at(id).weaponSwitch.pending(); ++i) world.step();
    require(world.players().at(id).weapons.slot() == 4, "Timed grenade selection did not complete");
    // Clearance succeeds, but physical launch rejects the faulty definition.
    // A later valid throw must still have its ammunition and no cooldown.
    auto& config = const_cast<viewer::GrenadeConfig&>(*world.players().at(id).weapons.equipped().config.grenade);
    const auto speed = config.throwSpeed;
    config.throwSpeed = 0;
    throwInput.sequence = 2; throwInput.left = true;
    world.submit(id, Commands{{throwInput}}); world.step();
    state = world.snapshot(id);
    require(state.grenades.empty() && state.players[0].loaded == 1 && state.players[0].reserve == 5 &&
            !state.players[0].reloadRemaining && !state.players[0].weaponCoolingDown && !world.players().at(id).shots,
            "A rejected launch committed a shot or consumed a grenade");
    const auto spent = state.players[0].equippedItem;
    config.throwSpeed = speed;
    auto localInventory = world.players().at(id).inventory;
    viewer::InventoryDrag local(localInventory);
    require(local.pickUp(spent), "Could not move the selected HE grenade");
    throwInput.sequence = 3; throwInput.left = false;
    throwInput.inventoryActions = {{viewer::InventoryDragActionKind::PickUp, spent, ""}};
    world.submit(id, Commands{{throwInput}}); world.step();
    throwInput.sequence = 4; throwInput.left = true;
    throwInput.inventoryActions.clear();
    world.submit(id, Commands{{throwInput}}); world.step();
    state = world.snapshot(id);
    require(state.grenades.size() == 1 && state.players[0].loaded == 1 && state.players[0].reserve == 4 &&
            state.players[0].equippedItem != spent && !world.players().at(id).inventory.owns(spent) &&
            state.players[0].reloadRemaining > 0 && state.players[0].weaponCoolingDown && world.players().at(id).shots == 1,
            "Server must consume the held grenade and start retrieving another inventory grenade");
    const auto packet = encode(state);
    const auto owner = std::get<Snapshot>(decode(packet.data(), packet.size())).players.front();
    applyInventoryQuantities(localInventory, owner);
    applyInventoryQuantities(localInventory, owner);
    require(owner.inventoryDragging && !owner.inventoryState && localInventory.placeholders().count(spent) &&
            !localInventory.owns(spent) && localInventory.hotbar()[6] == owner.equippedItem && localInventory.owns(owner.equippedItem),
            "Repeated server updates must retire the spent grenade once and keep the replacement shortcut");
    local.cancel();
    throwInput.sequence = 5;
    throwInput.inventoryActions = {{viewer::InventoryDragActionKind::Cancel, spent, ""}};
    world.submit(id, Commands{{throwInput}});
    bool exploded = false;
    for (int i = 0; i < 200; ++i) {
        world.step(); state = world.snapshot(id);
        exploded |= !state.explosions.empty();
    }
    require(exploded && state.grenades.empty() && !state.players[0].weaponCoolingDown && world.players().at(id).shots == 1,
            "Server must detonate the grenade once without repeating a held throw");
    require(state.players[0].loaded == 1 && state.players[0].reserve == 4 &&
            world.players().at(id).inventory.hotbar()[6] == state.players[0].equippedItem &&
            !world.players().at(id).weapons.carriedWeapon(spent) && state.players[0].inventoryState &&
            world.players().at(id).inventory.placeholders().empty() && !localInventory.owns(spent) &&
            applyInventory(localInventory, scene.initialInventory, *state.players[0].inventoryState),
            "Grenade autoreload must retrieve exactly one matching grenade from inventory");
    Snapshots snapshots;
    Snapshot event; event.tick = 1; event.explosions.push_back({1, {2, 3, 4}, .05f});
    snapshots.push(event, 10);
    require(std::abs(snapshots.explosions(10.4).at(0).age - .45f) < .0001f &&
            snapshots.explosions(11).at(0).age > .9f,
            "Client shrub motion must age confirmed events and settle during snapshot starvation");
    require(!snapshots.explosionLights(10).empty() && snapshots.explosionLights(10.2).empty(),
            "Client explosion lights must respect event age and expire during snapshot starvation");
    Snapshots delayed;
    Snapshot moving; moving.tick = 10; moving.grenades.push_back({1, {0, 1, 0}, {1, 0, 0, 0}});
    delayed.push(moving, 20);
    moving.tick = 11; delayed.push(moving, 20);
    Snapshot detonated; detonated.tick = 12; detonated.explosions.push_back({1, {0, 1, 0}, 0});
    delayed.push(detonated, 20);
    Scene replica(options, {}, std::nullopt, SceneRole::Replica);
    delayed.apply(replica, 20);
    require(delayed.grenades().empty() && !delayed.explosionLights(20).empty(),
            "An interpolated grenade must disappear on the same frame as its confirmed explosion light");
}
void serverMedical(const std::filesystem::path& asset) {
    using namespace multiplayer;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options); World world(scene);
    const auto id = world.join(), other = world.join();
    auto& player = const_cast<ServerPlayer&>(world.players().at(id));
    const auto supplyIds = test::startingItems(scene.initialInventory, player.inventory);
    const auto otherBandages = test::startingItems(scene.initialInventory, world.players().at(other).inventory).at("bandages");
    player.vitals.attributes().setUpperBodyMuscleMass(1.5f);
    player.vitals.attributes().setLowerBodyMuscleMass(.75f);
    player.vitals.attributes().setEyesight(.5f);
    const auto attributesSnapshot = world.snapshot(id);
    for (const auto& state : attributesSnapshot.players) {
        require(state.attributes.eyesight() == (state.id == id ? .5f : 1.f),
                "Server snapshots must retain each player's independent authoritative eyesight");
        if (state.id == id)
            require(state.attributes.upperBodyMuscleMass() == 1.5f && state.attributes.lowerBodyMuscleMass() == .75f,
                    "Server snapshots must publish authoritative muscle mass");
    }
    for (int tick = 0; tick < 5; ++tick) world.step(); // Allow the startup input buffer to open.
    require(std::abs(player.controller.movementSpeed(true) -
                5.625f * (1 - .0075f * player.inventory.carriedMassKg())) < .0001f &&
                player.controller.maximumStamina() == 1,
            "The server must derive movement from its player's muscle mass and carried equipment");
    const auto& otherPlayer = world.players().at(other);
    require(std::abs(otherPlayer.controller.movementSpeed(true) -
                6 * (1 - .005f * otherPlayer.inventory.carriedMassKg())) < .0001f,
            "One player's muscle mass must not affect another player's equipment penalty");
    player.vitals.applyDamage(.1f, viewer::InjuryBodyPart::LeftForearm);
    player.vitals.applyDamage(.2f, viewer::InjuryBodyPart::RightKnee);
    const auto wound = player.vitals.healthState().injuries()[0].id();
    Command treatment; treatment.sequence = 1;
    viewer::InventoryDragAction action;
    action.kind = viewer::InventoryDragActionKind::TreatInjury;
    action.item = supplyIds.at("bandages"); action.injury = wound;
    treatment.inventoryActions.push_back(action);
    const auto request = encode(Commands{{treatment}});
    const auto decoded = std::get<Commands>(decode(request.data(), request.size()));
    require(decoded.commands[0].inventoryActions[0].injury == wound,
            "Treatment protocol lost the stable wound ID");
    world.submit(id, decoded); world.submit(id, decoded); world.step();
    require(player.inventory.quantity(supplyIds.at("bandages")) == 3 &&
            !player.vitals.healthState().injuries()[0].modifiers().bleeding &&
            player.vitals.healthState().injuries()[1].modifiers().bleeding,
            "The server must dress only the chosen wound, once despite duplicate commands");
    const auto snapshot = world.snapshot(id);
    const auto bytes = encode(snapshot);
    const auto copy = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
    const auto& own = *std::find_if(copy.players.begin(), copy.players.end(), [&](const auto& p) { return p.id == id; });
    require(own.medical && own.medical->injuries().size() == 3 &&
            own.medical->injuries()[0].id() == wound && !own.medical->injuries()[0].modifiers().bleeding &&
            own.medical->injuries()[0].modifiers().dressing == viewer::Dressing::Standard &&
            own.medical->injuries()[0].bodyPart() == viewer::InjuryBodyPart::LeftForearm &&
            own.medical->injuries()[1].bodyPart() == viewer::InjuryBodyPart::RightKnee &&
            own.medical->injuries()[1].pain() == player.vitals.healthState().injuries()[1].pain() &&
            own.medical->injuries()[1].weakness() == player.vitals.healthState().injuries()[1].weakness() &&
            std::abs(own.health - own.medical->health()) < 1e-6f,
            "Replicated medical records must preserve wound identity, damage, blood loss and treatment");
    const auto& remote = *std::find_if(copy.players.begin(), copy.players.end(), [&](const auto& p) { return p.id == other; });
    require(!remote.medical && world.players().at(other).inventory.quantity(otherBandages) == 4,
            "Treatment and detailed medical records belong only to their player");
    treatment.sequence = 2; world.submit(id, Commands{{treatment}}); world.step();
    require(player.inventory.quantity(supplyIds.at("bandages")) == 3, "A stale treatment must consume no further bandage");
    treatment.sequence = 3;
    treatment.inventoryActions.clear();
    const auto kneeId = own.medical->injuries()[1].id();
    for (const auto* item : {"splints", "painkillers", "advanced_bandages", "splints", "painkillers", "bandages"}) {
        action.item = supplyIds.at(item);
        action.injury = action.item == supplyIds.at("painkillers") ? 0 : kneeId;
        treatment.inventoryActions.push_back(action);
    }
    const auto supplies = encode(Commands{{treatment}});
    world.submit(id, std::get<Commands>(decode(supplies.data(), supplies.size())));
    world.step();
    require(player.inventory.quantity(supplyIds.at("splints")) == 1 && player.inventory.quantity(supplyIds.at("painkillers")) == 1 &&
            player.inventory.quantity(supplyIds.at("advanced_bandages")) == 1 && player.inventory.quantity(supplyIds.at("bandages")) == 3,
            "The server must charge one dressing and splint on the knee, and two doses for the player");
    const auto updated = encode(world.snapshot(id));
    const auto response = std::get<Snapshot>(decode(updated.data(), updated.size()));
    const auto& treated = *std::find_if(response.players.begin(), response.players.end(), [&](const auto& p) { return p.id == id; });
    require(treated.medical && !treated.medical->bleeding() && treated.medical->painkillerDoses().size() == 2 &&
            std::abs(treated.medical->painRelief() - .3925f) < .0001f &&
            std::abs(treated.movement.injuryMovement.speed - .948125f) < .0001f,
            "The first treated snapshot must include both muscle-adjusted doses and improved movement");
    const auto& knee = treated.medical->injuries().at(1);
    require(knee.id() == kneeId && knee.modifiers().dressing == viewer::Dressing::Advanced &&
            knee.modifiers().splinted && std::abs(knee.pain() - .6f) < .0001f &&
            std::abs(treated.medical->feltPain(knee) - .2075f) < .0001f &&
            treated.medical->feltPain(treated.medical->injuries()[0]) == 0 &&
            std::abs(knee.weakness() - .15f) < .0001f, "Treatment status and scores must survive a snapshot round trip");
    auto inventory = scene.initialInventory;
    require(treated.inventoryState && applyInventory(inventory, scene.initialInventory, *treated.inventoryState) &&
            inventory.quantity(supplyIds.at("bandages")) == 3 && inventory.quantity(supplyIds.at("advanced_bandages")) == 1 &&
            inventory.quantity(supplyIds.at("painkillers")) == 1 && inventory.quantity(supplyIds.at("splints")) == 1,
            "The same snapshot must update the owner's carried supplies");
    for (const auto& state : world.snapshot(other).players)
        if (state.id == id) require(!state.medical, "Another player must not receive treatment records");
    const float before = player.vitals.health();
    for (int tick = 0; tick < 60; ++tick) world.step();
    require(player.vitals.health() > before, "The authoritative world must advance base health regeneration");
}
void serverReloadDuringMove(const std::filesystem::path& asset) {
    using namespace multiplayer;
    using Action = viewer::InventoryDragActionKind;
    Options options; options.map = asset; options.trees = options.forests = options.birds = false;
    options.zombieCount = options.dogCount = 0;
    for (bool holdThrown : {true, false}) {
        Scene scene(options);
        World world(scene);
        const auto id = world.join();
        const auto& player = world.players().at(id);
        Command command; command.slot = 5;
        const auto send = [&] {
            ++command.sequence;
            const auto bytes = encode(Commands{{command}});
            world.submit(id, std::get<Commands>(decode(bytes.data(), bytes.size())));
            world.step();
        };
        send();
        for (int i = 0; i < 1200 && player.weapons.slot() != 5; ++i) world.step();
        const auto spent = player.weapons.equipped().itemId;
        const auto picked = holdThrown ? spent : player.weapons.state(0).itemId;
        auto replica = player.inventory;
        viewer::InventoryDrag local(replica);
        require(local.pickUp(picked), "Client could not predict the pickup");
        command.inventoryActions = {{Action::PickUp, picked, ""}};
        send();
        command.inventoryActions.clear();
        command.left = true;
        send();
        require(player.weaponReload.pending() && !player.inventory.owns(spent),
                "Server did not spend the selected bottle before automatic retrieval");
        command.left = false;
        const auto replacement = player.weapons.equipped().itemId;
        for (int i = 0; i < 250 && player.weaponReload.pending(); ++i) world.step();
        require(player.inventory.held() && player.inventory.held()->item == picked &&
                player.weapons.equipped().loaded == 1 && player.inventory.owns(replacement) && !player.weaponReload.pending(),
                "Retrieval must preserve the replacement without ending the move");
        const auto bytes = encode(world.snapshot(id));
        const auto snapshot = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
        const auto& state = snapshot.players.front();
        const auto source = std::find(state.ammoItemIds.begin(), state.ammoItemIds.end(), spent);
        require(state.inventoryDragging && !state.inventoryState && source != state.ammoItemIds.end() &&
                state.ammoQuantities.at(source - state.ammoItemIds.begin()) == 0,
                "The moving player needs the consumed ID before a complete inventory can arrive");
        applyInventoryQuantities(replica, state);
        applyInventoryQuantities(replica, state);
        require(!replica.owns(spent) && replica.placeholders().size() == 1 && replica.owns(replacement) &&
                replica.items().size() == player.inventory.items().size() && state.reserve == 1,
                "Repeated updates consumed a second bottle");
        rejects([&] { captureInventory(player.inventory); }, "Captured a move in progress as a complete inventory");
        const auto other = world.join();
        for (const auto& peer : world.snapshot(other).players)
            require(std::find(peer.ammoItemIds.begin(), peer.ammoItemIds.end(), spent) == peer.ammoItemIds.end(),
                    "A peer received private inventory placeholders");
        if (holdThrown) {
            command.inventoryActions = {{Action::Cancel, picked, ""}};
            send();
        } else world.interruptConnection(id);
        local.cancel();
        const auto settled = world.snapshot(id);
        const auto& own = *std::find_if(settled.players.begin(), settled.players.end(), [&](const auto& p) { return p.id == id; });
        require(!own.inventoryDragging && own.inventoryState &&
                std::find(own.ammoItemIds.begin(), own.ammoItemIds.end(), spent) == own.ammoItemIds.end() &&
                player.inventory.placeholders().empty() && !player.inventory.placements().count(spent) &&
                applyInventory(replica, scene.initialInventory, *own.inventoryState) && !replica.owns(spent) &&
                replica.owns(player.weapons.state(0).itemId) && own.loaded == 1,
                "Cancellation or disconnection left a stale placement or reversed the reload");
    }
}
void serverInventoryDragIntent(const std::filesystem::path& asset) {
    using namespace multiplayer;
    using Action = viewer::InventoryDragAction;
    using Kind = viewer::InventoryDragActionKind;
    using Drop = viewer::InventoryDrop;
    Options options; options.map = asset; options.trees = options.forests = options.birds = false;
    options.zombieCount = options.dogCount = 0;
    Scene scene(options); clearExampleLiquids(scene); scene.model = ground();
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model);
    scene.spawnEye = {0, 1.7f, 0};
    World world(scene); const auto id = world.join();
    const auto& player = world.players().at(id);
    for (int i = 0; i < 5; ++i) world.step();
    std::uint64_t sequence = 0;
    const auto send = [&](Command command) {
        command.sequence = ++sequence;
        command.preserveEquippedSlot = true;
        reportFire(command);
        const auto bytes = encode(Commands{{command}});
        world.submit(id, std::get<Commands>(decode(bytes.data(), bytes.size())));
        world.step();
        require(player.resolved == sequence, "Inventory input was not processed");
    };
    const auto replay = [&](std::vector<Action> actions) {
        Command command; command.inventoryActions = std::move(actions);
        send(command);
    };
    const auto ids = test::startingItems(scene.initialInventory, player.inventory);
    const auto a = ids.at("he_grenade"), b = ids.at("he_grenade_2"), c = ids.at("he_grenade_3");
    const auto original = player.inventory.placements();
    const auto inCell = [&](const viewer::PlayerInventory& inventory, viewer::ItemId item, viewer::ItemId originalItem) {
        const auto& cell = original.at(originalItem);
        const auto& placement = inventory.placements().at(item);
        return placement.storage == cell.storage && placement.x == cell.x && placement.y == cell.y &&
            placement.rotation == cell.rotation;
    };
    const auto restored = [&] {
        const auto state = world.snapshot(id).players.front();
        return !state.inventoryDragging && state.inventoryState && state.resolved == sequence &&
            inCell(player.inventory, a, a) && inCell(player.inventory, b, b) && inCell(player.inventory, c, c);
    };

    // The client has not seen the reload or the rejected drop. Predict two
    // more moves using the apparently vacant cells before applying a correction.
    auto inventory = player.inventory;
    auto weapons = player.weapons;
    viewer::InventoryDrag local(inventory);
    viewer::GroundItems groundReplica(std::make_shared<viewer::PhysicsWorld>(), true);
    Command fire; fire.left = true; send(fire);
    Command reload; reload.reload = true; send(reload);
    require(player.weaponReload.pending() && local.pickUp(a) && groundReplica.drop(inventory, local, weapons,
        player.controller.feet(), player.camera.direction(), *scene.collision), "Could not predict the grenade drop during reload");
    replay({{Kind::PickUp, a, ""}, {Kind::DropGround, a, ""}});
    require(restored() && scene.groundItems->count() == 0 && !inventory.owns(a) && groundReplica.count() == 1,
        "The server must reject the predicted ground drop");
    const auto predictMove = [&](viewer::ItemId item, viewer::ItemId destination) {
        const auto& cell = original.at(destination);
        require(local.pickUp(item), "Could not pick up the next grenade");
        const auto check = local.drop(cell.storage, cell.x, cell.y);
        require(check.result == Drop::Free, "Predicted grenade cell should be empty");
        replay({{Kind::PickUp, item, ""}, Action::drop(item, cell.storage, cell.x, cell.y, check)});
        for (int i = 0; i < 300 && local.pending(); ++i) { local.advance(tickSeconds); world.step(); }
        require(!local.held() && inCell(inventory, item, destination), "Predicted move did not complete");
    };
    predictMove(b, a);
    require(restored(), "A predicted free drop must not start a swap or strand the earlier grenade in hand");
    predictMove(c, b);
    require(restored(), "A second stale move changed the authoritative placements");
    const auto bytes = encode(world.snapshot(id));
    const auto correction = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
    const auto& owner = correction.players.front();
    require(owner.inventoryState && applyInventory(inventory, scene.initialInventory, *owner.inventoryState),
        "Missing complete inventory after rejected moves");
    applyGround(groundReplica, scene.initialInventory, correction.groundItems);
    applyCarriedWeapons(weapons, inventory, owner);
    require(groundReplica.count() == 0 && inCell(inventory, a, a) && inCell(inventory, b, b) && inCell(inventory, c, c),
        "The correction must restore all three copies and remove the predicted ground item");

    const auto& first = original.at(a);
    const auto& second = original.at(b);
    const Action pick{Kind::PickUp, b, ""};
    const auto swap = Action::drop(b, first.storage, first.x, first.y, {Drop::Swap, a});
    replay({pick, {Kind::Rotate, b, "", 0, 0, 1}});
    require(player.inventory.held() && player.inventory.held()->item == b &&
            player.inventory.held()->rotation == (second.rotation + 90) % 360, "A matching rotation must reach the held item");
    replay({{Kind::Cancel, b, ""}});
    require(restored(), "Cancelling a rotation must restore the original orientation");
    replay({pick, {Kind::Rotate, c, "", 0, 0, 1}});
    require(restored(), "A rotation for a different item must cancel the drag");
    replay({pick, {Kind::PickUp, c, ""}});
    require(restored(), "A failed pickup must not leave the previous item in hand");
    replay({pick, Action::drop(c, first.storage, first.x, first.y, {Drop::Swap, a})});
    require(restored(), "A drop must name the actual held item");
    replay({pick, Action::drop(b, first.storage, first.x, first.y, {Drop::Swap, c})});
    require(restored(), "A swap must name the actual displaced item");
    replay({pick, Action::drop(b, first.storage, first.x, first.y, {Drop::Merge, a})});
    require(restored(), "A predicted merge must not become a swap");

    // A follow-up can arrive before the first timer expires. Check the
    // displaced item at execution, and undo the whole chain on a mismatch.
    const auto finishSwap = [&](viewer::ItemId displaced) {
        replay({pick, swap, Action::drop(displaced, second.storage, second.x, second.y, {Drop::Free})});
        require(player.inventoryDrag.pending() && player.pendingInventoryActions.size() == 1,
            "The follow-up drop must wait for the swap");
        for (int i = 0; i < 300 && player.inventoryDrag.pending(); ++i) world.step();
    };
    finishSwap(c);
    require(restored(), "A stale continuation must restore the whole swap");
    finishSwap(a);
    require(!player.inventory.held() && inCell(player.inventory, a, b) && inCell(player.inventory, b, a) &&
            inCell(player.inventory, c, c), "An intentional swap must still commit both items");
}
void serverInventoryAmmo(const std::filesystem::path& asset) {
    using namespace multiplayer;
    using Action = viewer::InventoryDragActionKind;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options); World world(scene); const auto id = world.join();
    const auto& player = world.players().at(id);
    const auto ids = test::startingItems(scene.initialInventory, player.inventory);
    const auto& firstStack = ids.at("pistol_rounds_1");
    const auto& secondStack = ids.at("pistol_rounds_2");
    // The delayed-move scenario reserves main-grid cell (2,9). Keep it free
    // independently of newly added starter crafting materials.
    viewer::InventoryDrag clearRags(const_cast<ServerPlayer&>(player).inventory);
    require(clearRags.pickUp(ids.at("rags")) && clearRags.release(),"Could not reserve the jitter fixture's destination cell");
    for (int i = 0; i < 5; ++i) world.step();
    std::uint64_t sequence = 0;
    const auto submit = [&](Command command) {
        command.sequence = ++sequence;
        reportFire(command);
        const auto bytes = encode(Commands{{command}});
        const auto received = std::get<Commands>(decode(bytes.data(), bytes.size()));
        world.submit(id, received); world.submit(id, received);
        world.step();
    };
    // Leave one vest cell free and make the reserve pistol stack slower to access.
    Command reserve;
    reserve.inventoryActions = {{Action::PickUp, secondStack, "", 0, 0, 0},
        viewer::InventoryDragAction::drop(secondStack, "backpack/tactical_backpack/main", 3, 8, {viewer::InventoryDrop::Free})};
    submit(reserve);
    for (int i = 0; i < 600 && player.inventoryDrag.pending(); ++i) world.step();
    require(!player.inventory.held(), "Reserve stack setup must complete");
    Command move;
    move.inventoryActions = {{Action::PickUp, firstStack, "", 0, 0, 0},
        viewer::InventoryDragAction::drop(firstStack, "body/tactical_vest/upper_left", 0, 1, {viewer::InventoryDrop::Free})};
    submit(move);
    require(player.inventoryDrag.pending() && world.snapshot(id).players[0].inventoryDragging,
            "A network inventory move must start authoritative storage access");
    for (int i = 0; i < 600 && player.inventoryDrag.pending(); ++i) world.step();
    require(!player.inventory.held() && player.inventory.locationOf(firstStack)->placement->storage == "body/tactical_vest/upper_left",
            "A replicated move must commit once, without repeating held actions");
    Command fire; fire.left = true; submit(fire);
    Command reload; reload.reload = true; submit(reload);
    require(player.weaponReload.pending() &&
            std::abs(player.weaponReload.duration() - (player.weapons.equipped().config.reloadTimeSeconds + .65)) < 1e-6,
            "Server reload must use the moved ammo stack's current pouch access time");
    for (int i = 0; i < 600 && player.weaponReload.pending(); ++i) world.step();
    require(player.inventory.quantity(firstStack) == 59 && player.inventory.quantity(secondStack) == 60,
            "Reload must consume the fastest matching stack after the network move");
    Command merge;
    merge.inventoryActions = {{Action::PickUp, secondStack, "", 0, 0, 0},
        viewer::InventoryDragAction::drop(secondStack, "body/tactical_vest/upper_left", 0, 1, {viewer::InventoryDrop::Merge, firstStack})};
    submit(merge);
    for (int i = 0; i < 600 && player.inventoryDrag.pending(); ++i) world.step();
    require(player.inventory.quantity(firstStack) == 60 && player.inventory.quantity(secondStack) == 59 &&
            player.inventory.ammoCount("pistol_rounds") == 119,
            "Network stack merge must preserve the source footprint and total ammo");
    const auto snapshot = world.snapshot(id).players[0];
    const auto stackCount=std::count_if(player.inventory.items().begin(),player.inventory.items().end(),[](const auto& entry) {
        return entry.second.inventory().stackable;
    });
    require(!snapshot.inventoryDragging && snapshot.inventoryPlacements.size() == player.inventory.items().size() &&
            snapshot.ammoQuantities.size() == static_cast<std::size_t>(stackCount),
            "Authoritative idle inventory must publish placements and all stack quantities");
    submit(fire);
    Command outward;
    outward.inventoryActions = {{Action::PickUp, firstStack, "", 0, 0, 0},
        viewer::InventoryDragAction::drop(firstStack, "backpack/tactical_backpack/main", 2, 9, {viewer::InventoryDrop::Free})};
    submit(outward);
    require(bool(player.inventoryDrag.pending()), "Jitter fixture must have a pending first move");
    // The client completed its first timer before this delayed server did.
    move.reload = true;
    submit(move);
    require(player.pendingInventoryActions.size() == 2, "Next move must wait behind the authoritative timer");
    for (int i = 0; i < 1200 && (player.inventoryDrag.pending() || !player.pendingInventoryActions.empty()); ++i) world.step();
    require(!player.inventory.held() && player.inventory.locationOf(firstStack)->placement->storage == "body/tactical_vest/upper_left" &&
            player.pendingInventoryActions.empty(), "Network jitter lost an acknowledged inventory move");
    require(player.weaponReload.pending() && std::abs(player.weaponReload.duration() - 2.15) < 1e-6,
            "A queued reload must wait for storage moves and use their completed access time");

    auto& overloaded = const_cast<ServerPlayer&>(player);
    overloaded.inventoryDrag.pickUp(firstStack);
    require(bool(player.inventory.held()), "Overflow fixture failed to reserve the stack");
    overloaded.pendingInventoryActions.resize(1024, {Action::Rotate, firstStack, ""});
    Command overflow;
    overflow.inventoryActions = {{Action::DropGround, firstStack, ""}};
    const auto previous = player.resolved;
    submit(overflow);
    const auto recovered = world.snapshot(id).players.front();
    require(recovered.resolved > previous && recovered.inventoryState && !recovered.inventoryDragging &&
            player.pendingInventoryActions.empty() && player.inventory.quantity(firstStack) == 60 &&
            player.inventory.locationOf(firstStack)->placement->storage == "body/tactical_vest/upper_left",
            "Inventory overflow must return the held stack, reject the drop and acknowledge the input");
}
void serverGroundInventory(const std::filesystem::path& asset) {
    using namespace multiplayer;
    using Action = viewer::InventoryDragActionKind;
    Options options; options.map=asset; options.trees=options.forests=false; options.zombieCount=0;
    Scene scene(options); clearExampleLiquids(scene); scene.model=ground();
    {
        auto measured = scene.initialInventory;
        require(measured.setQuantity(loadoutId("duct_tape"), 12375) && measured.setQuantity(loadoutId("wire_spool"), 625),
            "Fractional material replication fixture must accept metre quantities");
        Snapshot sent;
        PlayerState owner; owner.id = 1; owner.inventoryState = captureInventory(measured);
        sent.players.push_back(owner);
        const auto bytes = encode(sent);
        const auto received = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
        auto replica = scene.initialInventory;
        require(applyInventory(replica, scene.initialInventory, *received.players.front().inventoryState) &&
                replica.quantity(loadoutId("duct_tape")) == 12375 && replica.quantity(loadoutId("wire_spool")) == 625 &&
                replica.find(loadoutId("wire_spool"))->inventory().quantityUnit == "m",
            "Inventory replication must preserve fractional metre quantities and their units exactly");
    }
    scene.collision=std::make_unique<viewer::CollisionWorld>(scene.model,std::vector<viewer::TrunkCollider>{},scene.doors.get());
    scene.collision->setBoxes(scene.boxes.get()); scene.spawnEye={0,1.7f,0};
    World world(scene); const auto id=world.join();
    const auto& player=world.players().at(id);
    for (int i=0; i<5; ++i) world.step();
    std::uint64_t sequence=0;
    const auto submit=[&](std::vector<viewer::InventoryDragAction> actions) {
        Command command; command.sequence=++sequence; command.inventoryActions=std::move(actions);
        command.slot=static_cast<std::uint8_t>(player.weapons.slot());
        command.movement.yawDegrees=player.camera.yawDegrees(); command.pitch=player.camera.pitchDegrees();
        const auto encoded=encode(Commands{{command}});
        const auto decoded=std::get<Commands>(decode(encoded.data(),encoded.size()));
        world.submit(id,decoded); world.submit(id,decoded); world.step();
    };
    const auto rounds = test::startingItems(scene.initialInventory, player.inventory).at("pistol_rounds_1");
    const auto pistol = player.weapons.state(0).itemId;
    const auto original=player.inventory.placements().at(rounds);
    const float originalMass = player.inventory.carriedMassKg();
    const float originalSpeed = player.controller.movementSpeed(true);
    require(player.controller.movementState().equipmentMassKg == originalMass,
        "The authoritative player must begin with actual carried equipment mass");
    submit({{Action::PickUp,rounds,"",0,0,0}, {Action::DropGround,rounds,"",0,0,0}});
    require(scene.groundItems->count()==1 && !player.inventory.owns(rounds) &&
        player.inventory.ammoCount("pistol_rounds")==60, "Server ground drop must transfer ownership exactly once");
    require(std::abs(player.controller.movementState().equipmentMassKg - (originalMass - .72f)) < .0001f &&
        player.controller.movementSpeed(true) > originalSpeed,
        "Dropping ammunition must immediately reduce authoritative load and restore speed");
    const auto state=world.snapshot(id);
    const auto bytes=encode(state);
    const auto copy=std::get<Snapshot>(decode(bytes.data(),bytes.size()));
    auto replica=scene.initialInventory;
    viewer::GroundItems replicaGround(std::make_shared<viewer::PhysicsWorld>());
    require(copy.players[0].inventoryState && applyInventory(replica,scene.initialInventory,*copy.players[0].inventoryState),
        "Dynamic inventory ownership must survive snapshot serialization");
    applyGround(replicaGround,scene.initialInventory,copy.groundItems);
    require(!replica.owns(rounds) && replicaGround.count()==copy.groundItems.size() && groundPose(replicaGround,rounds).entry.quantity==60,
        "Ground replica lost item metadata or quantity");
    const auto groundId=groundPose(*scene.groundItems,rounds).entry.id;
    submit({{Action::TakeGround,0,original.storage,original.x,original.y,original.rotation/90,groundId}});
    require(scene.groundItems->count()==0 && player.inventory.quantity(rounds)==60,
        "Server ground pickup must restore the selected placement and quantity");
    require(player.controller.movementState().equipmentMassKg == originalMass &&
        player.controller.movementSpeed(true) == originalSpeed,
        "Picking up ammunition must restore its weight penalty on the same command");
    submit({{Action::TakeGround,0,original.storage,original.x,original.y,0,groundId}});
    require(player.inventory.ammoCount("pistol_rounds")==120, "Duplicate pickup duplicated ammunition");
    const auto farId=scene.groundItems->add(*player.inventory.find(rounds),7,{},player.controller.feet()+glm::vec3(5,0,0));
    submit({{Action::TakeGround,0,"backpack/tactical_backpack/main",3,8,0,farId}});
    require(scene.groundItems->count()==1 && player.inventory.ammoCount("pistol_rounds")==120,
        "Server must reject out-of-reach ground items even for a valid destination");
    const auto pistolPlacement=player.inventory.placements().at(pistol);
    submit({{Action::PickUp,pistol,"",0,0,0},{Action::DropGround,pistol,"",0,0,0}});
    require(!player.weapons.state(0).owned && !player.inventory.owns(pistol), "Ground weapon remained fireable on the server");
    const auto nearby=scene.groundItems->nearby(player.controller.feet());
    const auto nearbyPistol=std::find_if(nearby.begin(),nearby.end(),[&](const auto& entry) { return entry.item.id()==pistol; });
    require(nearbyPistol!=nearby.end() && std::none_of(nearby.begin(),nearby.end(),[&](const auto& entry) { return entry.id==farId; }),
        "Nearby ground query must find the dropped pistol and exclude the out-of-reach ammo");
    submit({{Action::TakeGround,0,pistolPlacement.storage,pistolPlacement.x,pistolPlacement.y,0,nearbyPistol->id}});
    require(player.weapons.state(0).owned && player.weapons.state(0).loaded==12 && player.inventory.hotbar()[2]==pistol,
        "Weapon pickup must restore its magazine and configured hotbar binding");
}
enum class PistolPickup { Store, EquipFromFists, SwapEquipped };
void otherPlayersPistol(const std::filesystem::path& asset, PistolPickup pickup) {
    using namespace multiplayer;
    using Action = viewer::InventoryDragActionKind;
    Options options; options.map = asset; options.trees = options.forests = options.cars = false; options.zombieCount = 0;
    Scene scene(options); clearExampleLiquids(scene); scene.model = ground();
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model);
    scene.spawnEye = {0, 1.7f, 0};
    World world(scene);
    const auto first = world.join(), second = world.join();
    auto& donor = const_cast<ServerPlayer&>(world.players().at(first));
    auto& recipient = const_cast<ServerPlayer&>(world.players().at(second));
    for (int i = 0; i < 5; ++i) world.step(); // Drain the server's input startup buffer.
    for (const auto& [id, item] : donor.inventory.items())
        require(item.id() == id && !recipient.inventory.owns(id) && !scene.initialInventory.owns(id),
            "Two starting loadouts must share definitions but no item or stack IDs");
    const auto incoming = donor.weapons.equipped().itemId;
    const auto original = recipient.weapons.equipped().itemId;
    require(donor.inventory.hotbar()[2] == incoming && recipient.inventory.hotbar()[2] == original &&
            donor.inventory.find(incoming)->prototype() == "pistol" && recipient.inventory.find(original)->prototype() == "pistol",
        "Each player must start with a shortcut to their own pistol");
    const bool equip = pickup != PistolPickup::Store;
    const bool swap = pickup == PistolPickup::SwapEquipped;
    require(recipient.inventory.assignShortcut(7, {}), "Could not free a shortcut");
    if (!swap) {
        const auto pocket = test::startingItems(scene.initialInventory, recipient.inventory).at("molotovs_2");
        require(recipient.inventory.consumeGrenade(pocket) && recipient.weapons.discardItem(pocket),
                "Could not make room for a second pistol");
        if (equip) require(recipient.weapons.equip(viewer::punchSlot), "Could not put away the original pistol");
    }
    donor.weapons.trigger(true);
    require(donor.weapons.fire(1), "Could not distinguish the two magazines");
    donor.weapons.trigger(false);
    const auto ready = donor.weapons.equipped().readyAt;
    const auto serial = scene.groundItems->instances().lastSerial();
    const auto submit = [&](std::uint32_t id, const viewer::Camera& aim, std::vector<viewer::InventoryDragAction> actions) {
        Command command; command.sequence = 1; command.preserveEquippedSlot = true;
        command.movement.yawDegrees = aim.yawDegrees(); command.pitch = aim.pitchDegrees();
        command.inventoryActions = std::move(actions);
        const auto bytes = encode(Commands{{command}});
        const auto packet = std::get<Commands>(decode(bytes.data(), bytes.size()));
        world.submit(id, packet); world.submit(id, packet); world.step();
    };
    submit(first, donor.camera, {{Action::PickUp, incoming, ""}, {Action::DropGround, incoming, ""}});
    const auto dropped = groundPose(*scene.groundItems, incoming);
    require(!donor.inventory.owns(incoming) && dropped.entry.weapon && dropped.entry.weapon->loaded == 11,
        "Dropping the donor's pistol changed its identity or magazine");
    const auto aim = recipient.camera.aimed(dropped.body.center - recipient.camera.position());
    submit(second, aim, {{equip ? Action::EquipGround : Action::PickUpBackpack, 0, ""}});
    require(scene.groundItems->count() == (swap ? 1u : 0u) && scene.groundItems->instances().lastSerial() == serial,
        "Picking up another player's pistol must transfer the same instance exactly once");
    if (swap) {
        const auto outgoing = groundPose(*scene.groundItems, original).entry;
        require(outgoing.weapon && outgoing.weapon->loaded == 12 && recipient.inventory.shortcutGround(original) == outgoing.id,
            "Swapping pistols must drop the recipient's original magazine and keep its shortcut on that ground body");
    }
    const auto check = [&](const viewer::PlayerInventory& inventory, const viewer::Weapons& weapons) {
        const auto own = weapons.carriedWeapon(original), other = weapons.carriedWeapon(incoming);
        require(swap ? !inventory.owns(original) && !own : inventory.owns(original) && own && own->loaded == 12,
            "Only a direct swap should remove the original pistol from storage");
        require(inventory.owns(incoming) && inventory.hotbar()[2] == original &&
                inventory.hotbar()[7] == incoming && other && other->loaded == 11 &&
                std::abs(other->readyAt - ready) < 1e-5, "The pistols must keep distinct shortcuts, magazines and cooldowns");
        require(weapons.equipped().itemId == (equip ? incoming : original),
            "H must equip the donor's exact pistol and G must keep the original equipped");
    };
    check(recipient.inventory, recipient.weapons);
    const auto bytes = encode(world.snapshot(second));
    const auto copy = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
    const auto state = std::find_if(copy.players.begin(), copy.players.end(), [second](const auto& p) { return p.id == second; });
    auto inventory = scene.initialInventory;
    auto weapons = scene.initialWeapons;
    require(state != copy.players.end() && state->inventoryState &&
            applyInventory(inventory, scene.initialInventory, *state->inventoryState), "Could not replicate the pistol transfer");
    applyCarriedWeapons(weapons, inventory, *state);
    check(inventory, weapons);
}
void serverEditableHotbar(const std::filesystem::path& asset) {
    using namespace multiplayer;
    using Action = viewer::InventoryDragActionKind;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options); clearExampleLiquids(scene); scene.model = ground();
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model);
    scene.spawnEye = {0, 1.7f, 0};
    World world(scene); const auto id = world.join();
    const auto& player = world.players().at(id);
    for (int i = 0; i < 5; ++i) world.step();
    std::uint64_t sequence = 0;
    const auto pistol = player.weapons.state(0).itemId;
    const auto submit = [&](std::vector<viewer::InventoryDragAction> actions, bool retrieve = false, bool run = false) {
        Command c; c.sequence = ++sequence; c.slot = static_cast<std::uint8_t>(retrieve ? 0 : player.weapons.slot());
        c.movement.yawDegrees = 0; c.inventoryActions = std::move(actions);
        c.movement.forward = run ? 1.f : 0.f; c.movement.run = run;
        const auto bytes = encode(Commands{{c}});
        world.submit(id, std::get<Commands>(decode(bytes.data(), bytes.size()))); world.step();
    };
    submit({{Action::AssignShortcut, pistol, "", 9}, {Action::AssignShortcut, 0, "", 2}});
    require(player.inventory.hotbar()[9] == pistol && player.inventory.hotbar()[2].empty() && player.weapons.slot() == 0,
        "Server assignment edits must change only the shared hotbar");
    submit({{Action::SwapShortcuts, 0, "", 8, 9}});
    require(player.inventory.hotbar()[8] == pistol, "Server slot swapping lost the item reference");
    submit({{Action::AssignShortcut, 99999, "", 8}});
    require(player.inventory.hotbar()[8] == pistol, "An unowned unknown item must not replace an authoritative binding");
    submit({{Action::PickUp, pistol, ""}, {Action::DropGround, pistol, ""}});
    require(!player.inventory.owns(pistol) && player.inventory.hotbar()[8] == pistol && scene.groundItems->count() == 1,
        "A dropped weapon must retain its edited binding without being automatically reacquired");
    const auto snapshot = world.snapshot(id);
    const auto bytes = encode(snapshot);
    const auto received = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
    auto replica = scene.initialInventory;
    require(received.players[0].inventoryState && applyInventory(replica, scene.initialInventory, *received.players[0].inventoryState) &&
        !replica.owns(pistol) && replica.hotbar()[8] == pistol && replica.shortcutItem(pistol) &&
        replica.shortcutGround(pistol) == player.inventory.shortcutGround(pistol),
        "Dropped bindings and world identity must survive inventory snapshot serialization");
    const auto start = player.controller.feet();
    submit({}, true);
    require(player.weaponSwitch.pending() && player.inventory.owns(pistol) && scene.groundItems->count() == 0,
        "Confirming a reachable ground shortcut must acquire it at switch start");
    for (int i = 0; i < 500; ++i) submit({}, true, true);
    require(!player.weaponSwitch.pending() && player.weapons.slot() == 0 &&
        glm::distance(start, player.controller.feet()) > 3 && player.weapons.state(0).loaded == 12,
        "Walking beyond interaction reach must not cancel an accepted authoritative weapon switch");
    Command invalid; invalid.inventoryActions = {{Action::AssignShortcut, pistol, "", 10}};
    rejects([&] { encode(Commands{{invalid}}); }, "Protocol accepted an out-of-range shortcut assignment");
}
void serverGroundShortcuts(const std::filesystem::path& asset) {
    using namespace multiplayer;
    using Action = viewer::InventoryDragActionKind;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options); clearExampleLiquids(scene); scene.model = ground();
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model);
    scene.spawnEye = {0, 1.7f, 0};
    World world(scene); const auto id = world.join();
    const auto& player = world.players().at(id);
    for (int i = 0; i < 5; ++i) world.step();
    std::uint64_t sequence = 0;
    const auto pistol = player.weapons.state(0).itemId;
    const auto shotgun = player.weapons.state(2).itemId;
    const auto grenade = player.weapons.state(4).itemId;
    const auto molotov = player.weapons.state(5).itemId;
    const auto submit = [&](std::vector<viewer::InventoryDragAction> actions, float yaw = 0) {
        Command c; c.sequence = ++sequence; c.slot = static_cast<std::uint8_t>(player.weapons.slot());
        c.movement.yawDegrees = yaw; c.inventoryActions = std::move(actions);
        const auto bytes = encode(Commands{{c}});
        const auto decoded = std::get<Commands>(decode(bytes.data(), bytes.size()));
        world.submit(id, decoded); world.submit(id, decoded); world.step();
    };
    const auto placeAtAim = [&](viewer::ItemId item, glm::vec3 direction) {
        const auto count = scene.groundItems->count();
        submit({{Action::PickUp, item, ""}, {Action::DropGround, item, ""}});
        for (int i = 0; i < 600 && (player.inventoryDrag.pending() || !player.pendingInventoryActions.empty()); ++i)
            submit({});
        require(scene.groundItems->count() == count + 1 && !player.inventory.owns(item),
            "Shortcut target setup must finish the real inventory access and physical drop");
        const auto entry = groundPose(*scene.groundItems,item).entry;
        scene.groundItems->erase(entry.id);
        return scene.groundItems->place(entry.item, entry.quantity, entry.weapon, player.camera.position() + direction * .8f);
    };
    placeAtAim(pistol, {0, 0, -1});
    const auto beforePickup = player.weapons.slot();
    submit({{Action::PickUpBackpack, 0, ""}}, -90);
    require(player.inventory.owns(pistol) && player.inventory.placements().at(pistol).storage ==
        "body/hip_holster/holster" && player.weapons.slot() == beforePickup,
        "G must use the current command aim and store in the free holster without equipping");
    submit({{Action::AssignShortcut, 0, "", 3}, {Action::AssignShortcut, 0, "", 6}});
    for (const auto& item : {grenade, molotov}) {
        placeAtAim(item, {0, 0, -1});
        submit({{Action::PickUpBackpack, 0, ""}}, -90);
    }
    const auto snapshot = world.snapshot(id);
    require(player.inventory.hotbar()[3] == grenade && player.inventory.hotbar()[6] == molotov &&
            snapshot.players.front().inventoryState && snapshot.players.front().inventoryState->hotbar == player.inventory.hotbar(),
            "The server must publish grenade and Molotov shortcuts in pickup order");
    for (int i = 0; i < 600 && player.weapons.slot() != viewer::handlingSlot; ++i) {
        Command handling; handling.sequence = ++sequence;
        handling.slot = static_cast<std::uint8_t>(viewer::handlingSlot); handling.movement.yawDegrees = 0;
        world.submit(id, Commands{{handling}}); world.step();
    }
    require(player.weapons.slot() == viewer::handlingSlot && !player.weaponSwitch.pending(),
        "Shortcut fixture must finish equipping the free-hand skill");
    placeAtAim(pistol, {1, 0, 0});
    submit({{Action::EquipGround, 0, ""}});
    require(player.weapons.slot() == 0 && player.weapons.state(0).loaded == 12 && scene.groundItems->count() == 0,
        "H must equip the acquired weapon without restoring the command's previous skill slot");
    for (int i = 0; i < 3; ++i) {
        Command stale; stale.sequence = ++sequence; stale.slot = static_cast<std::uint8_t>(viewer::handlingSlot);
        stale.preserveEquippedSlot = true;
        world.submit(id, Commands{{stale}}); world.step();
    }
    require(player.weapons.slot() == 0 && !player.weaponSwitch.pending(),
        "Commands sent before H acknowledgement must preserve the new authoritative slot");
    placeAtAim(shotgun, {1, 0, 0});
    submit({{Action::EquipGround, 0, ""}});
    require(player.weapons.slot() == 2 && player.inventory.placements().at(shotgun).storage == "body/left_shoulder_sling/carry" &&
        player.inventory.placements().at(shotgun).rotation == 90 && !player.inventory.owns(pistol) &&
        scene.groundItems->count() == 1 && groundPose(*scene.groundItems,pistol).entry.item.id() == pistol,
        "H must transfer the target once and drop the previously equipped weapon");
    submit({{Action::DiscardEquipped, 0, ""}});
    require(!player.inventory.owns(shotgun) && scene.groundItems->count() == 2,
        "F outside free-hand mode must discard the equipped weapon once");
}
void serverHandInventory(const std::filesystem::path& asset) {
    using namespace multiplayer;
    using Action = viewer::InventoryDragActionKind;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options); clearExampleLiquids(scene); scene.model = ground();
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model, std::vector<viewer::TrunkCollider>{}, scene.doors.get());
    scene.spawnEye = {0,1.7f,0};
    World world(scene); const auto id = world.join();
    const auto& player = world.players().at(id);
    for (int tick = 0; tick < 5; ++tick) world.step();
    std::uint64_t sequence = 0;
    const auto pistol = player.weapons.state(0).itemId;
    const auto axe = test::startingItems(scene.initialInventory, player.inventory).at("reference_axe");
    const auto submit = [&](std::vector<viewer::InventoryDragAction> actions = {}, bool left = true) {
        Command c; c.sequence = ++sequence; c.slot = static_cast<std::uint8_t>(player.weapons.slot());
        c.objectHandling = true; c.left = left; c.inventoryActions = std::move(actions);
        c.movement.yawDegrees = player.camera.yawDegrees(); c.pitch = player.camera.pitchDegrees();
        const auto bytes = encode(Commands{{c}});
        const auto decoded = std::get<Commands>(decode(bytes.data(), bytes.size()));
        world.submit(id, decoded); world.submit(id, decoded); world.step();
    };
    // Keep room for the regrabbed pistol independently of the starter loadout.
    submit({{Action::HandPickUp,axe,""}});
    for (int tick = 0; tick < 600 && !player.interaction.grabbing(); ++tick) submit();
    require(player.interaction.grabbing(), "Could not retrieve the reference axe to clear fixture storage");
    submit({{Action::HandRelease,0,""}}, false);
    require(!player.inventory.owns(axe) && scene.groundItems->count() == 1,
        "Shortcut fixture must release the reference axe before clearing its ground prop");
    scene.groundItems->erase(groundPose(*scene.groundItems,axe).entry.id);
    const auto original = player.inventory.placements().at(pistol);
    submit({{Action::HandPickUp,pistol,""}});
    require(player.handInventory.active() && player.handInventory.remaining() > 0 && scene.groundItems->count() == 0,
        "Network retrieval must wait for authoritative inventory access time");
    const auto bytes = encode(world.snapshot(id));
    const auto snapshot = std::get<Snapshot>(decode(bytes.data(), bytes.size()));
    require(snapshot.players[0].handInventoryActive && snapshot.players[0].handAccessRemaining > 0,
        "Retrieval access progress must survive snapshot serialization");
    submit({{Action::HandRelease,0,""}}, false);
    require(!player.handInventory.active() && player.inventory.placements().at(pistol).storage == original.storage &&
        scene.groundItems->count() == 0, "Releasing before retrieval completes must cancel safely on the server");
    submit({{Action::HandPickUp,pistol,""}});
    for (int tick = 0; tick < 120 && !player.interaction.grabbing(); ++tick) submit();
    require(player.interaction.grabbing() && scene.groundItems->count() == 1,
        "Completed network retrieval must create a physical grip exactly once");
    for (int tick = 0; tick < 10; ++tick) submit(); // Drawer closed; left remains held.
    submit({{Action::HandStore,0,""}}, false);
    require(!player.handInventory.active() && scene.groundItems->count() == 0 &&
        player.inventory.placements().at(pistol).storage == original.storage && player.weapons.state(0).loaded == 12,
        "Returning a continuous network grip must restore its original placement and magazine");
    submit({{Action::HandPickUp,pistol,""}});
    for (int tick = 0; tick < 120 && !player.interaction.grabbing(); ++tick) submit();
    require(player.interaction.grabbing(), "Could not retrieve the pistol before interrupting input");
    for (int tick = 0; tick < 20; ++tick) world.step();
    const auto& returned = player.inventory.placements().at(pistol);
    require(!player.handInventory.active() && !player.interaction.grabbing() && scene.groundItems->count() == 0 &&
        returned.storage == original.storage && returned.x == original.x && returned.y == original.y &&
        returned.rotation == original.rotation && player.weapons.state(0).loaded == 12,
        "Interrupted input must put the retrieved weapon back in its reserved slot with its magazine");
    submit({{Action::HandPickUp,pistol,""}});
    for (int tick = 0; tick < 120 && !player.interaction.grabbing(); ++tick) submit();
    submit({{Action::HandRelease,0,""}}, false);
    require(!player.inventory.owns(pistol) && !player.weapons.state(0).owned && scene.groundItems->count() == 1,
        "Network release must commit physical ownership exactly once");
    const auto released = world.snapshot(id);
    require(released.players[0].inventoryState && !released.players[0].handInventoryActive,
        "A completed physical drop must publish a reconciliable inventory snapshot");
    submit();
    require(player.interaction.grabbing(), "A released item must be grabbable through normal world interaction");
    submit({{Action::HandStore,0,""}}, false);
    require(scene.groundItems->count() == 0 && player.inventory.placements().at(pistol).storage ==
        "body/hip_holster/holster", "A regrabbed pistol must return through the drawer into the free holster");
    scene.groundItems->place(*player.inventory.find(pistol), 0, viewer::WeaponItem{0,12,0},
        player.camera.position() + player.camera.direction() * .7f);
    submit();
    require(player.interaction.grabbing(), "Could not grab the duplicate equipment rejection fixture");
    submit({{Action::HandStore,0,""}}, false);
    require(scene.groundItems->count() == 1 && player.handInventory.rejectedStores() == 1,
        "A rejected authoritative return must keep the world item and publish feedback");
    const auto rejectionBytes = encode(world.snapshot(id));
    const auto rejected = std::get<Snapshot>(decode(rejectionBytes.data(), rejectionBytes.size()));
    require(rejected.players[0].handStoreRejections == 1,
        "Rejected inventory returns must reach the client through serialized snapshots");
}
void inputRecovery(const std::filesystem::path& asset) {
    using namespace multiplayer;
    Options options; options.map = asset; options.trees = options.forests = false; options.zombieCount = 0;
    Scene scene(options); scene.model = ground();
    scene.collision = std::make_unique<viewer::CollisionWorld>(scene.model, std::vector<viewer::TrunkCollider>{}, scene.doors.get());
    scene.collision->setBoxes(scene.boxes.get()); scene.spawnEye = {0, 1.7f, 0};
    World world(scene); const auto id = world.join();
    Prediction client; client.reconcile(world.snapshot(id).players.front(), *scene.collision);
    std::deque<Commands> transit;
    // Leave time for the actual storage access and reload after each lost burst.
    for (int frame = 0; frame < 3600; ++frame) {
        const int cycle = frame % 600;
        const int lossEnd = frame < 1800 ? 90 : 150;
        Command c; c.movement.forward = cycle < 300 ? 1 : -1; c.movement.yawDegrees = 0;
        c.movement.toggleProne = cycle == 68;
        c.left = cycle == 70; c.reload = cycle == 76;
        reportFire(c);
        client.advance(c, *scene.collision);
        transit.push_back(client.commandsToSend());
        if (transit.size() > 3) {
            if (cycle < 60 || cycle >= lossEnd) {
                world.submit(id, transit.front()); world.submit(id, transit.front());
            }
            transit.pop_front();
        }
        const auto before = world.players().at(id).controller.feet();
        world.step();
        const auto& player = world.players().at(id);
        require(glm::distance(before, player.controller.feet()) <= 3 * tickSeconds + .0001f,
            "Input catch-up advanced movement faster than real time");
        require(world.tick() == static_cast<std::uint64_t>(frame + 1), "Input catch-up advanced the world clock");
        if (frame % 3 == 2) client.reconcile(world.snapshot(id).players.front(), *scene.collision);
        if (cycle == 599) {
            require(client.outstanding() <= 8, "Recovered connection retained its input backlog");
            const auto cycles = static_cast<std::uint64_t>(frame / 600 + 1);
            require(player.shots == cycles && player.weapons.equipped().loaded == 12,
                "Input catch-up lost or repeated a click/reload");
            require(player.controller.stance() == (cycles % 2 ? viewer::PlayerStance::Prone : viewer::PlayerStance::Standing),
                "Input catch-up lost or repeated a prone toggle");
        }
    }
    const auto flood = world.join();
    Commands batch;
    for (std::uint64_t seq = 1; seq <= 64; ++seq) {
        Command c; c.sequence = seq; c.movement.forward = 1; c.movement.yawDegrees = 0; c.movement.run = true;
        batch.commands.push_back(c);
        if (batch.commands.size() == 32) { world.submit(flood, batch); batch.commands.clear(); }
    }
    const auto before = world.players().at(flood).controller.feet();
    world.step();
    require(glm::distance(before, world.players().at(flood).controller.feet()) <= 6 * tickSeconds + .0001f,
        "Flooding commands increased running speed");

    const auto gap = world.join();
    Command first; first.sequence = 1; first.movement.toggleProne = true;
    auto last = first; last.sequence = 40;
    world.submit(gap, Commands{{first, last}});
    for (int i = 0; i < 8; ++i) world.step();
    require(world.players().at(gap).resolved == 1, "Newest input hint acknowledged missing button actions");
    for (std::uint64_t seq = 2; seq < 40; ++seq) {
        Command c; c.sequence = seq; batch.commands.push_back(c);
        if (batch.commands.size() == 32) { world.submit(gap, batch); batch.commands.clear(); }
    }
    world.submit(gap, batch);
    for (int i = 0; i < 24; ++i) { world.submit(gap, Commands{}); world.step(); }
    for (int i = 0; i < 45; ++i) world.step();
    require(world.players().at(gap).resolved == 40 && world.players().at(gap).controller.stance() == viewer::PlayerStance::Standing,
        "Filling an input gap lost ordered button actions");
}
}
int main(int argc, char** argv) {
    try {
        protocol(); bindingLineProtocol(); playerHealthProtocol(); playerAttributesProtocol(); fragments(); prediction(); muscleMassPrediction(); injuryPrediction(); seatedExertionPrediction(); swimPrediction(); leanPrediction(); swingMovementPrediction(); partialPosturePrediction(); predictionPresentation(); physicsPoses(); multiplayerPerception(); occludedShooting();
        vehicleJumpPrediction();
        if (argc != 2) throw std::runtime_error("Test asset argument missing");
        for (auto crossing : {Crossing::jump, Crossing::run, Crossing::climb, Crossing::ledge})
            vaultPrediction(argv[1], crossing);
        remotePostureInterpolation(argv[1]); bindingPreviewMatchesDisplayedProps(argv[1]); triggerResets(argv[1]); serverCommands(argv[1]); replicationViewOrdering(argv[1]); catchUpWeapons(argv[1]); queuedInputTimeout(argv[1]); inputRecovery(argv[1]); serverObjectHandling(argv[1]); serverCraftingGestures(argv[1]); serverBindingSnapshots(argv[1]); serverAutomaticObjectThrows(argv[1]); temporaryObjectHandling(argv[1]); serverGrenades(argv[1]); serverMolotov(argv[1]); serverMolotov(argv[1],true); serverChargedGrenades(argv[1]); serverUndergrowth(argv[1]); serverMedical(argv[1]); serverInventoryAmmo(argv[1]); serverGroundInventory(argv[1]); serverGroundShortcuts(argv[1]); serverHandInventory(argv[1]);
        serverReloadDuringMove(argv[1]);
        serverInventoryDragIntent(argv[1]);
        serverDrowning(argv[1]);
        serverEditableHotbar(argv[1]);
        otherPlayersPistol(argv[1], PistolPickup::Store);
        otherPlayersPistol(argv[1], PistolPickup::EquipFromFists);
        otherPlayersPistol(argv[1], PistolPickup::SwapEquipped);
        std::cout << "Multiplayer core checks passed\n"; return 0;
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
