#include "world.hpp"
#include "pellet_impacts.hpp"
#include "window_layer.hpp"
#include "player_medical.hpp"
#include "player_fighting.hpp"
#include "sleep_threat.hpp"
#include "physics_impacts.hpp"
#include "inventory_state.hpp"
#include "signals.hpp"
#include "simulation_clock.hpp"
#include "zombie_animation.hpp"
#include "vehicle_player.hpp"
#include "water_interaction.hpp"
#include "weapon_accuracy.hpp"
#include "interaction_camera.hpp"
#include "grip_placement.hpp"
#include "torch_item.hpp"
#include "player_eyesight.hpp"
#include "player_fall_pose.hpp"
#include "player_pose.hpp"
#include "resources.hpp"
#include <random>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <iostream>

namespace multiplayer {
namespace {
glm::vec3 shotMuzzlePosition(const ServerPlayer& player, const Command& command) {
    const auto origin = player.camera.position();
    if (command.firearmShot && command.firearmShot->muzzlePosition) {
        const auto muzzle = *command.firearmShot->muzzlePosition;
        const auto delta = muzzle - origin;
        // Cosmetic client prediction can lead the authoritative player pose.
        // An implausible muzzle falls back without changing shot acceptance.
        if (std::isfinite(muzzle.x) && std::isfinite(muzzle.y) && std::isfinite(muzzle.z) &&
            glm::dot(delta, delta) <= 30.f * 30.f) return muzzle;
    }
    return origin + player.camera.direction() * .5f - glm::vec3(0, .15f, 0);
}

bool validFirearmReport(const Scene& scene, const ServerPlayer& player, const Command& command) {
    if (!command.firearmShot || command.firearmShot->slot != player.weapons.slot()) return false;
    if (!std::isfinite(command.firearmShot->aimOffsetDegrees.x) ||
        !std::isfinite(command.firearmShot->aimOffsetDegrees.y)) return false;
    if (command.firearmShot->scope>2 || (command.firearmShot->scope && !player.weapons.equipped().config.hasScope)) return false;
    const auto& reports = command.firearmShot->hits;
    const auto pellets = static_cast<std::size_t>(player.weapons.equipped().config.pellets);
    if (reports.size()+command.firearmShot->dogHits.size() > pellets || pellets > maxFirearmHits) return false;
    std::array<bool, maxFirearmHits> seen{};
    for (const auto& report : reports) {
        const auto& hit = report.hit;
        if (report.pellet >= pellets || report.pellet >= maxFirearmHits || seen[report.pellet] ||
            hit.zombie >= scene.zombies.instances.size() || hit.bone < -1 || hit.joint < -1 ||
            !std::isfinite(hit.point.x) || !std::isfinite(hit.point.y) || !std::isfinite(hit.point.z) ||
            glm::any(glm::greaterThan(glm::abs(hit.point), glm::vec3(1e6f)))) return false;
        seen[report.pellet] = true;
        const auto& instance = scene.zombies.instances[hit.zombie];
        // A target may have died since the client rendered it. Its report then
        // applies no damage, while the otherwise valid firing event still uses ammo.
        if (instance.asset >= scene.zombies.assets.size()) return false;
        if (hit.bone >= 0 && std::size_t(hit.bone) >= scene.zombies.assets[instance.asset].skeleton.size()) return false;
        if (hit.joint >= 0 && (instance.asset >= scene.zombies.dismembermentAssets.size() ||
            std::size_t(hit.joint) >= scene.zombies.dismembermentAssets[instance.asset].joints.size())) return false;
        if (hit.woundRegion && *hit.woundRegion != viewer::ZombieWoundRegion::torso &&
            *hit.woundRegion != viewer::ZombieWoundRegion::head) return false;
    }
    for (const auto& report : command.firearmShot->dogHits) {
        if (report.pellet >= pellets || seen[report.pellet] || report.dog >= scene.dogs.instances.size()) return false;
        seen[report.pellet] = true;
    }
    return true;
}
void applyInventoryActions(ServerPlayer& player, Scene& scene, const Command& command,
                           const VehicleSeats& seats, std::uint32_t id, const CampaignSession* campaign) {
    const bool onFoot=seats.car(id)==noVehicle;
    const bool crafting = command.crafting && onFoot;
    const bool temporaryHandling = command.objectHandling || crafting;
    if (player.interaction.craftingMode() && !crafting)
        player.handInventory.finishCraftingPlacement(player.interaction,*scene.groundItems,player.weapons);
    player.interaction.setCraftingMode(crafting,scene.groundItems.get());
    if (player.interaction.takeNailDriven())
        player.handInventory.finishCraftingPlacement(player.interaction,*scene.groundItems,player.weapons);
    const auto camera = viewer::interactionCamera(player.camera,command.interactionDirection);
    auto& drag = player.inventoryDrag;
    while (!player.pendingInventoryActions.empty()) {
        const auto& action = player.pendingInventoryActions.front();
        const bool holdingItem = drag.held() && drag.held()->item == action.item;
        // Network jitter can deliver the next locally completed move before
        // its server timer finishes. Preserve action order across that timer.
        if (drag.pending() && (action.kind != viewer::InventoryDragActionKind::Cancel || !holdingItem)) break;
        if (player.handInventory.active() && action.kind != viewer::InventoryDragActionKind::HandStore &&
            action.kind != viewer::InventoryDragActionKind::HandRelease &&
            action.kind != viewer::InventoryDragActionKind::HandGrabWorld &&
            action.kind != viewer::InventoryDragActionKind::HandEndDrag &&
            action.kind != viewer::InventoryDragActionKind::SetGripBegin &&
            action.kind != viewer::InventoryDragActionKind::PickUpBackpack &&
            action.kind != viewer::InventoryDragActionKind::EquipGround) {
            player.pendingInventoryActions.pop_front(); continue;
        }
        switch (action.kind) {
        case viewer::InventoryDragActionKind::AssignShortcut:
            player.inventory.assignShortcut(action.x, action.skill.empty() ? viewer::Shortcut(action.item) : viewer::Shortcut::forSkill(action.skill));
            break;
        case viewer::InventoryDragActionKind::SwapShortcuts:
            player.inventory.swapShortcuts(action.x, action.y);
            break;
        case viewer::InventoryDragActionKind::SetGripBegin:
            if (crafting && command.interactionDirection && !command.cancelInteraction &&
                !player.weaponSwitch.pending() && !player.weaponReload.pending()) {
                player.handInventory.finishCraftingPlacement(player.interaction,*scene.groundItems,player.weapons);
                if (player.handInventory.active())
                    player.handInventory.release(player.interaction,*scene.groundItems,player.weapons);
                scene.groundItems->grips(scene.boxes.get());
                player.interaction.beginSetGrip(camera);
            }
            break;
        case viewer::InventoryDragActionKind::PickUpBackpack:
            if (onFoot && !player.weaponSwitch.pending() && !player.weaponReload.pending()) {
                player.interaction.finishSetGrip();
                player.handInventory.pickUp(player.interaction, *scene.groundItems, player.weapons,
                    camera, *scene.collision);
            }
            break;
        case viewer::InventoryDragActionKind::EquipGround:
            if (onFoot && !player.weaponSwitch.pending() && !player.weaponReload.pending()) {
                player.interaction.finishSetGrip();
                player.handInventory.equip(player.interaction, *scene.groundItems, player.weapons,
                    camera, *scene.collision, player.velocity);
            }
            break;
        case viewer::InventoryDragActionKind::DiscardEquipped:
            if (onFoot && !player.weaponSwitch.pending() && !player.weaponReload.pending() &&
                !temporaryHandling && player.weapons.slot() != viewer::handlingSlot)
                scene.groundItems->discard(player.weapons, player.inventory, player.camera, *scene.collision, player.velocity);
            break;
        case viewer::InventoryDragActionKind::TreatInjury:
            if (!drag.held() &&
                viewer::applyMedicalItem(player.vitals.healthState(), player.inventory, action.item, action.injury))
                player.controller.setMovementHealth(player.vitals.healthState());
            break;
        case viewer::InventoryDragActionKind::HandPickUp:
            if (onFoot && !player.weaponSwitch.pending() && !player.weaponReload.pending() &&
                (temporaryHandling || player.weapons.slot() == viewer::handlingSlot)) {
                player.interaction.finishSetGrip();
                player.handInventory.begin(action.item,crafting);
            }
            break;
        case viewer::InventoryDragActionKind::HandGrabWorld:
            if (onFoot && (crafting || command.objectHandling || player.weapons.slot() == viewer::handlingSlot) &&
                !command.cancelInteraction && command.interactionDirection &&
                glm::dot(*command.interactionDirection,player.camera.direction()) > 0 &&
                !player.weaponSwitch.pending() && !player.weaponReload.pending()) {
                player.interaction.press(viewer::Hand::Left,camera,*scene.doors,*scene.boxes,*scene.collision,
                    viewer::SimulationClock::instance().seconds());
                if (player.interaction.takeNailDriven())
                    player.handInventory.finishCraftingPlacement(player.interaction,*scene.groundItems,player.weapons);
            }
            break;
        case viewer::InventoryDragActionKind::HandEndDrag:
            if (crafting) {
                if (!command.interactionDirection && player.interaction.settingGrip()) player.interaction.cancel();
                else player.interaction.endCraftingDrag(camera);
                (void)player.interaction.takeNailDriven();
                player.handInventory.finishCraftingPlacement(player.interaction,*scene.groundItems,player.weapons);
            }
            break;
        case viewer::InventoryDragActionKind::HandStore:
            player.handInventory.store(player.interaction, *scene.groundItems, player.weapons);
            break;
        case viewer::InventoryDragActionKind::HandRelease:
            player.handInventory.release(player.interaction, *scene.groundItems, player.weapons);
            break;
        case viewer::InventoryDragActionKind::PickUp:
            if (!drag.pickUp(action.item)) drag.cancel();
            break;
        case viewer::InventoryDragActionKind::Rotate:
            if (holdingItem) drag.rotate(action.turns);
            else drag.cancel();
            break;
        case viewer::InventoryDragActionKind::Drop: {
            // A rejected earlier transfer can turn a predicted free cell into
            // a swap. Roll back the unfinished chain so the owner can resync.
            const auto actual = drag.preview(action.storage, action.x, action.y);
            if (!holdingItem || actual.result == viewer::InventoryDrop::Rejected ||
                actual.result != action.expectedDrop.result || actual.displaced != action.expectedDrop.displaced)
                drag.cancel();
            else drag.drop(action.storage, action.x, action.y);
            break;
        }
        case viewer::InventoryDragActionKind::Cancel: drag.cancel(); break;
        case viewer::InventoryDragActionKind::DropGround:
            if (holdingItem && !player.weaponSwitch.pending())
                scene.groundItems->drop(player.inventory, drag, player.weapons,
                    player.controller.feet(), player.camera.direction(), *scene.collision,seats.cabinSeat(id));
            // A rejected world transfer must restore the held item, otherwise
            // a predicted client completion can leave the server stuck in hand.
            if (drag.held()) drag.cancel();
            break;
        case viewer::InventoryDragActionKind::TakeGround:
            if (!onFoot && campaign && campaign->requiresOnFootPickup(action.ground)) break;
            if (!player.weaponSwitch.pending()) scene.groundItems->take(action.ground, player.inventory, player.weapons,
                {action.storage, action.x, action.y, action.turns * 90}, player.controller.feet());
            break;
        }
        player.pendingInventoryActions.pop_front();
    }
}
}
ServerPlayer::ServerPlayer(const viewer::Weapons& initialWeapons, const viewer::PlayerInventory& initialInventory,
                           std::shared_ptr<viewer::PhysicsWorld> world)
    : weapons(initialWeapons), inventory(initialInventory), inventoryDrag(inventory), handInventory(inventory), body(std::move(world),controller.config().eyeHeight) {
    weapons.syncAmmo(inventory);
    controller.setEquipmentMassKg(inventory.carriedMassKg());
    held.slot = static_cast<std::uint8_t>(weapons.slot());
}
World::World(Scene& scene, MissionOptions mission) : scene_(scene), birds_(scene), vehicleSeats_(scene),
    physicsScene_(scene.physics, *scene.collision, scene.model.boundsMin, scene.model.boundsMax),
    stakes_(*scene.groundItems,scene.physics,*scene.collision,&scene.zombies),
    interiors_(scene.model, *scene.doors, 1), zombieDoors_(scene.physics), melee_(scene.physics),
    playerGaits_(resourceRoot() / "assets/player/locomotion.json"), missionOptions_(std::move(mission)) {
    viewer::SimulationClock::instance().reset();
    // Synthetic scenes can replace their collision world after construction.
    if (!scene.zombieCollisions) scene.zombieCollisions = std::make_unique<viewer::ZombiePlayerCollision>(scene.zombies);
    scene.collision->setCharacterContacts(scene.zombieCollisions->source());
    scene.zombies.setBloodParticlesEnabled(false);
    scene.zombies.attachPhysics(scene.physics);
    scene.zombies.setHouseNavigation(scene.floorplans.get());
    scene.zombies.setRagdollCleanupHeight(scene.model.boundsMin.y - 10.f);
    physicsScene_.prewarmGround(scene.spawnEye);
    if (scene.race) race_ = std::make_unique<RaceSession>(scene);
    if (scene.arenaMode) arena_ = std::make_unique<ArenaSession>(scene);
    else if (!scene.campaignMode && !scene.vehicles->count()) {
        if (scene.vehiclePlacements) {
            viewer::placeVehicles(*scene.vehicles, *scene.vehiclePlacements, *scene.collision);
            std::cout << "Loaded " << scene.vehicles->count() << " parked cars with repeatable server-selected types (seed "
                      << viewer::vehiclePlacementSeed << ")\n";
        } else {
            std::mt19937 random(viewer::vehiclePlacementSeed);
            const auto type = std::uniform_int_distribution<std::size_t>(0,scene.vehicles->typeCount()-1)(random);
            if (viewer::placeVehicleNear(*scene.vehicles, *scene.collision, scene.spawnEye, scene.model.boundsMin, scene.model.boundsMax,type)) {
                const auto p = scene.vehicles->pose(0).chassis.center;
                std::cout << "Vehicle placed at " << p.x << ',' << p.y << ',' << p.z << '\n';
            }
        }
    }
    scene.dogs.setPhysicsWorld(scene.physics);
    if (scene.campaignMode) {
        seatFits_=viewer::loadPlayerSeatFits(resourceRoot() / "assets/player/seats.json");
        if (!missionOptions_.enabled || missionOptions_.campaignRun.empty()) throw std::runtime_error("Campaign requires a host save and briefing");
        campaignRun_=CampaignSaves(missionOptions_.campaignDirectory).read(missionOptions_.campaignRun);
        campaign_=std::make_unique<CampaignSession>(scene,*campaignRun_);
        checkpoint_=restoreCheckpoint(campaignRun_->checkpoint);
        held_=checkpoint_.deployedCount!=0;
        baseline_=campaignRun_->baseline;
    }
    if (missionOptions_.enabled) {
        if (!campaign_ && !missionOptions_.scaledScenario) {
            for (const auto& actor:scene.zombies.instances) startingZombies_.push_back({actor.restRoot,actor.removed});
        }
        startingDogs_=scene.dogs.instances;
        startingItems_=scene.groundItems->poses();
        for (std::size_t car=0;car<scene.vehicles->count();++car) startingVehicles_.push_back(scene.vehicles->pose(car));
    }
}
std::uint32_t World::join(const std::string& characterName,const std::string& library,const std::string& character,
                          bool owner,bool expectsAppearance) {
    if (players_.size() >= maxPlayers || nextPlayer_ >= firstBodyAppearance) throw std::runtime_error("Server full");
    const auto id = nextPlayer_++;
    auto& player = players_.try_emplace(id, scene_.initialWeapons, scene_.initialInventory, scene_.physics).first->second;
    player.controller.setDayLengthSeconds(scene_.dayNight.dayLengthSeconds);
    player.characterName = characterName.empty() ? "Player " + std::to_string(id) : characterName;
    player.libraryId=library.empty() ? "session-"+std::to_string(id) : library;
    player.operatorId=character.empty() ? "default" : character;
    player.expectsAppearance=campaign_ && expectsAppearance;
    player.undergrowth = viewer::UndergrowthEmitter(id);
    player.deployed = !missionOptions_.enabled;
    try {
        if (!campaign_) scene_.groundItems->instances().issueLoadout(player.inventory, player.weapons);
        if (campaign_) {
            for (const auto& [otherId,other]:players_)
                if (id!=otherId && other.key()==player.key()) throw std::runtime_error("Operator already in use");
            loadOperator(player);
        }
        if (race_ && player.deployed) race_->join(id, vehicleSeats_, player.controller, player.camera, viewer::SimulationClock::instance().seconds());
        else {
            auto spawn = scene_.spawnEye;
            spawn.x += static_cast<float>((id - 1) % maxPlayers) * 1.0f;
            if (!player.controller.spawn(spawn, *scene_.collision)) throw std::runtime_error("No safe player spawn");
            player.camera.setPosition(player.controller.eyePosition());
            player.camera.setOrientation(scene_.spawnOrientation.x, scene_.spawnOrientation.y);
        }
    } catch (...) { vehicleSeats_.leave(id); players_.erase(id); throw; }
    player.held.movement.yawDegrees = player.camera.yawDegrees();
    player.held.pitch = player.camera.pitchDegrees();
    player.lastPacketTick = tick_;
    if (owner && !owner_) owner_=id;
    if (player.deployed) sleepPlan_.join(id, viewer::SimulationClock::instance().seconds());
    return id;
}
void World::interruptConnection(std::uint32_t id) {
    auto& player = players_.at(id);
    player.pending.clear();
    player.resolved = player.lastViewSequence = 0;
    player.kick.cancel();
    player.spray={};
    player.punchSequence = player.punchTick = 0;
    player.punchHistory = {};
    player.started = false;
    Command neutral;
    neutral.movement.yawDegrees = player.camera.yawDegrees();
    neutral.pitch = player.camera.pitchDegrees();
    neutral.movement.jump = vehicleSeats_.car(id) != noVehicle; // Brake while unattended.
    neutral.preserveEquippedSlot = true;
    neutral.flashlight = player.held.flashlight;
    player.held = std::move(neutral);
    player.context = {};
    player.reloadRequested = false;
    player.weapons.cancelTrigger();
    player.inventoryDrag.cancel();
    player.pendingInventoryActions.clear();
    player.handInventory.interrupt(player.interaction, *scene_.groundItems, player.weapons);
    // Reliable transfers and their acknowledgements belonged to the old socket.
    player.replication = Replication{};
    player.replicationView.reset();
    player.birdTick.reset();
}
void World::leave(std::uint32_t id) {
    const auto it = players_.find(id);
    if (it != players_.end()) {
        if (id==owner_) { owner_=0; recall_.reset(); }
        if (campaign_ && it->second.deployed) {
            withdraw(id);
            if (std::none_of(players_.begin(),players_.end(),[](const auto& p){return p.second.deployed;}))
                finishField("Session paused.",FieldEnd::Pause);
            else saveCampaign();
        }
        vehicleSeats_.leave(id);
        if (race_) race_->leave(id);
        it->second.handInventory.release(it->second.interaction, *scene_.groundItems, it->second.weapons);
        players_.erase(it);
        sleepPlan_.leave(id, viewer::SimulationClock::instance().seconds());
    }
}
void World::submit(std::uint32_t id, const Commands& commands) {
    if (commands.missionAttempt!=missionAttempt_) return;
    auto& player = players_.at(id);
    if (commands.snapshotTick > tick_) throw std::runtime_error("Client acknowledged a future snapshot");
    player.replication.acknowledgeSnapshot(commands.snapshotTick);
    if (commands.view && !commands.commands.empty() &&
        commands.commands.back().sequence > player.lastViewSequence &&
        commands.commands.back().sequence >= player.resolved &&
        glm::distance(commands.view->eye, player.camera.position()) <= 30.f) {
        player.replicationView = commands.view;
        player.lastViewSequence = commands.commands.back().sequence;
    }
    for (const auto& c : commands.commands) {
        if (c.sequence <= player.resolved) continue;
        if (c.sequence - player.resolved > 180) throw std::runtime_error("Client command window exceeded");
        player.pending.emplace(c.sequence, c);
    }
    player.lastPacketTick = tick_;
}
void World::emitNoise(const viewer::NoiseEvent& noise, double now) {
    if (const auto sound = viewer::noiseImpactSound(noise)) sounds_.impact(tick_, *sound);
    scene_.zombies.makeNoise(noise);
    scene_.dogs.makeNoise(noise);
    for (const auto& [id, player] : players_) {
        if (sleepPlan_.state().inSleepSession(id) && sleepPlan_.hearNoise(noise, player.controller.eyePosition(), now)) break;
    }
}
void World::step(Clock::time_point wallTime) {
    ++tick_;
    // Network ticks and animation/event timestamps keep running in briefing.
    auto& clock = viewer::SimulationClock::instance();
    clock.advance(tickSeconds);
    if (missionOptions_.enabled) {
        updateRecall(wallTime);
        for (auto& [id,player]:players_) if (!missionRunning_ || !player.playing()) {
            (void)id;
            if (!player.pending.empty()) player.resolved=player.pending.rbegin()->first;
            player.pending.clear(); player.held={}; player.held.sequence=player.resolved;
        }
        if (!missionRunning_ || (won_ && std::none_of(players_.begin(),players_.end(),[](const auto& p){return p.second.playing();}))) return;
    }
    // Count only steps that simulate the field. Sleep schedules more such steps.
    if (campaign_) ++checkpoint_.elapsedTicks;
    const double worldSeconds = campaign_ ? double(checkpoint_.elapsedTicks) / 60 : clock.seconds();
#if GD_CAMPAIGN_TRACE
    viewer::ZombieTrace::Scope capture(trace_.get());
    if (trace_) trace_->step(tick_, clock.seconds(), scene_.dayNight.hourAt(worldSeconds),
                             campaignRun_->completed + (won_ ? 0u : 1u), missionAttempt_);
#endif
    sounds_.expire(tick_);
    std::vector<glm::vec3> interiorObservers;
    interiorObservers.reserve(players_.size());
    for (auto& [id, player] : players_) {
        if (!player.playing()) continue;
        interiorObservers.push_back(player.controller.feet());
        player.vitals.advance(tickSeconds, scene_.dayNight, sleepPlan_.state().asleep(id));
    }
    if (auto* windows=scene_.collision->windows()) {
        std::vector<viewer::WindowView> views;
        for (const auto& [id,p]:players_) if (p.playing()) {
            const float fov=p.replicationView && p.weapons.equipped().config.hasScope ?
                p.replicationView->verticalFov:60.f;
            views.push_back({p.camera.position(),1.f/std::tan(glm::radians(fov*.5f))});
        }
        windows->setObservers(std::move(views));
    }
    auto interiorSupports = scene_.zombies.physicsSupportPositions();
    for (const auto& [id,player]:players_)
        if (player.deployed && !player.playing()) interiorSupports.push_back(player.controller.feet());
    const auto revision=scene_.floorplans->revision();
    interiors_.stream(*scene_.floorplans, *scene_.groundItems, *scene_.boxes, scene_.initialInventory,
                      interiorObservers, interiorSupports, [&](const auto& plan) {
                          return scene_.zombies.releaseInterior(plan, [&] { return fallen_.release(plan); });
                      });
    if (revision!=scene_.floorplans->revision()) {
        scene_.zombies.activateInteriors(*scene_.floorplans);
        fallen_.activate(scene_.physics,*scene_.floorplans);
    }
    interiors_.furnish(*scene_.floorplans, *scene_.collision, physicsScene_, *scene_.boxes, *scene_.groundItems,
                      maxBoxes, interiorObservers);
    for (const auto position : interiorObservers) physicsScene_.prewarmGround(position);
    if (scene_.interiorZombies)
        scene_.interiorZombies->update(*scene_.floorplans, scene_.zombies, *scene_.collision, interiorObservers, scene_.dayNight);
    const double now = clock.seconds();
    finishSleep(now);
    scene_.zombies.setSleepTravel(sleepPlan_.state().rate() > 1, *scene_.collision);
    std::vector<viewer::ZombiePlayer> targets;
    std::vector<viewer::ScentEmitter> scentEmitters;
    std::vector<viewer::NoiseEvent> noises;
    struct Shot {
        glm::vec3 origin;
        std::vector<glm::vec3> directions;
        viewer::ShotCaliber caliber;
        FirearmShot report;
        std::uint32_t shooter;
    };
    std::vector<Shot> shots;
    std::vector<viewer::MeleePlayer> bodies;
    bodies.reserve(players_.size());
    targets.reserve(players_.size());
    const auto grabDoorFeedback = [&](std::uint32_t id, ServerPlayer& player, std::optional<std::size_t> previous) {
        if (const auto grip=player.interaction.grabbedPanel()) {
            // Both the HUD cursor and direct hand commands acquire grips.
            for (const auto& [otherId,other]:players_)
                if (id!=otherId && other.interaction.grabbedPanel()==grip) {
                    player.interaction.cancel();
                    return;
                }
        }
        const auto door = player.interaction.grabbedDoor();
        if (!door || door == previous) return;
        if (std::abs(scene_.doors->angle(*door)) <= .025f)
            sounds_.emit(tick_, SoundKind::doorLatch, id, scene_.doors->panel(*door).center);
    };
    for (auto& [id, player] : players_) {
        if (!player.playing()) continue;
        player.inventoryDrag.advance(tickSeconds);
        player.house.update(player.controller.feet(), now, scene_.floorplans->footprints());
        const auto previousDoor = player.interaction.grabbedDoor();
        if (!player.fall.active()) applyInventoryActions(player, scene_, player.held, vehicleSeats_, id, campaign_.get());
        grabDoorFeedback(id, player, previousDoor);
        bodies.push_back({player.body, id});
        if (!arena_ || player.vitals.health()>0) {
            targets.push_back({player.controller.feet(), player.controller.eyeHeight(), player.controller.bodyHeight(),
                               id, player.velocity, player.controller.bodyRadius(), player.house.house(), player.controller.collisionBox(),
                               sleepPlan_.state().guarding(id), player.controller.leanOffset()});
            if (campaign_ || (scene_.zombies.perceptionEnabled() && !scene_.zombies.instances.empty())) {
                player.sightPoints = viewer::playerSightPoints(advancePlayerPose(id, player));
                targets.back().rigSight = &player.sightPoints;
            }
        }
        scentEmitters.push_back({player.controller.feet(),player.vitals.bleeding(),player.house.outside()});
    }
    // Advance living poses from the start-of-tick player state before aim and
    // contacts. Do not move them again between the solve and its snapshot.
    if (!scene_.dogs.instances.empty()) scene_.dogs.updateScent(now,scentEmitters);
    scene_.dogs.updateBehavior(tickSeconds, targets, *scene_.collision, now, scene_.zombies.detachedParts());
    const auto receiveAttack = [&](const auto& hit) {
        const auto it = players_.find(hit.player);
        if (it == players_.end()) return;
        auto& player = it->second;
        const auto result = viewer::receivePlayerHit(player.vitals, player.controller, &player.body,
            viewer::playerHitPose(player.controller), hit);
        if (result == viewer::PlayerHitResult::ignored) return;
        if (result == viewer::PlayerHitResult::blocked) {
            ++player.combatFeedback.deflections;
            sounds_.impact(tick_, viewer::punchImpact(player.body));
        } else {
            ++player.combatFeedback.receivedHits;
            player.combatFeedback.receivedDirection = hit.direction;
        }
    };
    for (const auto& hit : scene_.dogs.attackHits()) receiveAttack(hit);
    scene_.zombies.updateBehaviorForPlayers(tickSeconds, targets, *scene_.collision, now);
    for (const auto& noise : scene_.zombies.attackNoises()) emitNoise(noise, now);
    if (scene_.zombies.takeSleepTravelThreat()) sleepPlan_.wake(viewer::SleepWakeReason::Threat, now);
    for (const auto& hit : scene_.zombies.attackHits()) receiveAttack(hit);
    for (auto& [id, player] : players_) {
        if (!player.playing()) continue;
        glm::vec3 tickVelocity{0};
        player.controller.setMovementHealth(player.vitals.healthState());
        player.controller.setMovementAttributes(player.vitals.attributes());
        player.weapons.setMeleeStrength(player.vitals.attributes().upperBodyMuscleMass());
        player.signals.erase(std::remove_if(player.signals.begin(), player.signals.end(),
            [&](const SignalState& signal) { return signal.expires <= tick_; }), player.signals.end());
        const auto playerWater = [&] {
            const auto car = vehicleSeats_.car(id);
            return viewer::waterExposure(*scene_.collision,player.controller.eyePosition(),
                car == noVehicle ? std::nullopt : std::optional<std::size_t>(car));
        };
        if (player.weaponReload.pending() && playerWater().submerged()) player.weaponReload.cancel(player.weapons);
        player.weaponReload.update(player.weapons, player.inventory, now);
        player.weapons.syncAmmo(player.inventory);
        const bool completedSwitch = player.weaponSwitch.update(player.weapons, player.inventory, now);
        if (completedSwitch && player.held.left) player.triggerNeedsRelease = true;
        if (completedSwitch && player.held.right) player.secondaryNeedsRelease = true;
        // A small startup buffer absorbs ordinary packet jitter without delaying local prediction.
        if (!player.started && (player.pending.size() >= 3 || tick_ - player.lastPacketTick > 3)) player.started = true;
        // Drain jitter backlogs using the existing 120 Hz substeps, never extra movement time.
        const int inputs = player.pending.size() > 3 ? 2 : 1;
        for (int input = 0; input < inputs; ++input) {
            auto command = player.held;
            command.firearmShot.reset(); // A held/synthesized input cannot repeat an old hit report.
            command.switchItem = 0;
            command.preserveEquippedSlot = true; // Only a new command can request a draw.
            bool consumed = false;
            command.movement.toggleProne = false; command.reload = false; command.drag = {}; command.gripScroll = 0;
            command.inventoryActions.clear();
            command.signal = SignalKind::None;
            command.removeMapMark = 0;
            command.sleepAction.reset();
            command.contextAction = false;
            command.punchWindow = false;
            command.toggleRadio = false;
            if (player.started && !player.pending.empty()) {
                const auto first = player.pending.begin();
                if (first->first == player.resolved + 1) {
                    command = first->second; player.resolved = first->first; player.pending.erase(first);
                    consumed = true;
                }
            }
            // Timeout only synthesized held input; queued actions must execute before acknowledgement.
            if (!consumed && tick_ - player.lastPacketTick > 12) {
                player.weapons.cancelTrigger(); // Timeout cancels a charged grenade instead of releasing it.
                command.movement = {}; command.movement.yawDegrees = player.camera.yawDegrees();
                command.left = command.right = command.throwHeld = command.reload = command.guard = false;
                command.firearm = {};
                command.crafting = false; command.interactionDirection.reset();
                command.contextAction = false;
                command.movement.jump = vehicleSeats_.car(id) != noVehicle; // Stop an unattended car.
                command.horn = false;
                player.handInventory.interrupt(player.interaction, *scene_.groundItems, player.weapons);
            }
            if (arena_) constrainArenaCommand(command,player.vitals.health()>0 && !arena_->progress().finished);
            player.camera.setOrientation(command.movement.yawDegrees, command.pitch);
            if (command.sleepAction && !player.fall.active()) applySleepAction(id, *command.sleepAction, now);
            if (sleepPlan_.state().inSleepSession(id)) {
                player.context = {};
                player.kick.cancel();
                player.weapons.cancelTrigger();
                player.interaction.cancel();
                player.inventoryDrag.cancel();
                player.pendingInventoryActions.clear();
                player.handInventory.release(player.interaction, *scene_.groundItems, player.weapons);
                if (sleepPlan_.state().asleep(id))
                    player.controller.restSleeping(tickSeconds / inputs);
                else player.controller.standGuard(tickSeconds / inputs);
                player.velocity = {};
                player.body.follow(player.camera.position(), player.camera.direction(), false);
                player.spray={};
                // Acknowledge incoming sequences while suppressing gameplay actions.
                command.left = command.right = command.throwHeld = false; command.inventoryActions.clear(); command.firearmShot.reset();
                command.firearm = {};
                command.movement = {}; command.movement.yawDegrees = player.camera.yawDegrees();
                command.horn = false;
                player.held = command;
                continue;
            }
            // The input queue and acknowledgements keep running while the
            // shared physics world owns this player. No walking/action replay.
            const auto physical = [&](bool launched) {
                if (vehicleSeats_.car(id)!=noVehicle || (!player.fall.active() && player.vitals.health()<=0))
                    return false;
                if (!player.fall.input(tickSeconds/inputs,command.movement,launched,player.controller,
                                       *scene_.collision,scene_.physics)) return false;
                player.handInventory.release(player.interaction,*scene_.groundItems,player.weapons);
                player.interaction.cancel();
                player.weaponReload.cancel(player.weapons);
                player.weapons.cancelTrigger();
                player.kick.cancel();
                player.context = {};
                player.spray = {};
                player.body.follow(player.camera.position(),player.camera.direction(),false);
                player.triggerNeedsRelease |= command.left;
                player.secondaryNeedsRelease |= command.right;
                player.held = {};
                player.held.movement = command.movement;
                player.held.pitch = command.pitch;
                player.held.slot = player.weapons.slot();
                player.held.flashlight = command.flashlight;
                return true;
            };
            if (physical(false)) continue;
            if (player.pendingInventoryActions.size() + command.inventoryActions.size() > 1024) {
                // A lost drop/cancel could strand a predicted drag forever.
                // Discard only unfinished inventory work and publish the
                // committed inventory when acknowledging this command.
                player.inventoryDrag.cancel();
                player.pendingInventoryActions.clear();
                player.handInventory.interrupt(player.interaction, *scene_.groundItems, player.weapons);
                command.inventoryActions.clear();
                std::cerr << "Cancelled overflowing inventory queue for player " << id << '\n';
            }
            player.pendingInventoryActions.insert(player.pendingInventoryActions.end(), command.inventoryActions.begin(), command.inventoryActions.end());
            const auto slotBeforeInventory = player.weapons.slot();
            const auto previousDoor = player.interaction.grabbedDoor();
            applyInventoryActions(player, scene_, command, vehicleSeats_, id, campaign_.get());
            grabDoorFeedback(id, player, previousDoor);
            player.controller.setEquipmentMassKg(player.inventory.carriedMassKg());
            if (player.weapons.slot() != slotBeforeInventory) {
                command.slot = static_cast<std::uint8_t>(player.weapons.slot());
                player.triggerNeedsRelease |= command.left;
                player.secondaryNeedsRelease |= command.right;
                command.left = command.right = command.throwHeld = false;
            }
            if (player.weaponSwitch.pending() || player.weaponReload.pending() || command.cancelInteraction ||
                player.vitals.health() <= 0) command.punchWindow = false;
            if (command.cancelInteraction || player.vitals.health() <= 0) command.toggleRadio = false;
            command.movement.pitchDegrees = command.pitch;
            if (player.handInventory.active() || player.vitals.health() <= 0 || player.controller.movementState().vault)
                player.context = {};
            else {
                std::optional<viewer::VehicleSeatRef> seat;
                bool driving = false, busy = false;
                if (const auto car = vehicleSeats_.car(id); car != noVehicle) {
                    seat = {car,vehicleSeats_.seat(id)};
                    const auto& access = vehicleSeats_.access(id);
                    driving = access.driving;
                    busy = access.climb || access.strike;
                }
                if (seat) {
                    const bool manual = !busy && !driving && command.objectHandling && command.left && !command.cancelInteraction;
                    player.context.dragSeatDoor(player.camera,*scene_.collision,*seat,manual,command.drag);
                    if (command.objectHandling) command.left = command.punchWindow = false;
                }
                const auto latch = player.context.update(tickSeconds/inputs,command.contextAction && !busy,
                    player.camera,*scene_.doors,*scene_.collision,player.interaction,command.movement.crouch,seat,driving,
                    [&](const viewer::ContextAction& action) {
                        for (const auto& [otherId,other] : players_)
                            if (otherId != id && other.deployed && action.conflicts(other.interaction,other.context))
                                return true;
                        return false;
                    });
                if (latch && std::abs(scene_.doors->angle(*latch)) <= .025f)
                    sounds_.emit(tick_,SoundKind::doorLatch,id,scene_.doors->panel(*latch).center);
            }
            if (vehicleSeats_.move(id,tickSeconds/inputs,command,player.controller,player.camera,
                                   !arena_ && !player.interaction.grabbing() && !player.handInventory.active(),
                                   player.context.vehicle)) {
                if (player.context.vehicle.kind == viewer::VehicleUse::launched && physical(true)) continue;
                // Never turn a crossing into impact velocity.
                tickVelocity = {};
                player.handInventory.release(player.interaction, *scene_.groundItems, player.weapons); player.weapons.cancelTrigger();
                player.triggerNeedsRelease = command.left;
                player.secondaryNeedsRelease = command.right;
            }
            const bool seated = vehicleSeats_.car(id) != noVehicle;
            glm::vec3 playerVelocity{0};
            if (seated) {
                vehicleSeats_.drive(id, command);
                vehicleSeats_.updateSeat(id, player.controller, player.camera);
                const bool submerged = viewer::vehicleMouthSubmerged(*scene_.vehicles, vehicleSeats_.car(id),
                                                                     player.controller.eyePosition());
                auto seatedInput = command.movement;
                const auto& access = vehicleSeats_.access(id);
                if (command.horn && !command.cancelInteraction && player.vitals.health() > 0 &&
                    vehicleSeats_.seat(id) == 0 && !access.climb && !access.strike) {
                    if (const auto noise = scene_.vehicles->pressHorn(vehicleSeats_.car(id))) noises.push_back(*noise);
                }
                if (access.climb || access.strike || vehicleSeats_.seat(id) == viewer::vehicleTrunk) seatedInput.lean = 0;
                if (access.climb || access.strike) command.left = command.reload = false;
                player.controller.updateSeated(tickSeconds / inputs, seatedInput, *scene_.collision, submerged);
                player.vitals.drown(player.controller.drowningDamage());
                playerVelocity = scene_.vehicles->velocity(vehicleSeats_.car(id));
                if (access.climb || access.strike || (command.slot >= 4 && command.slot != viewer::punchSlot))
                    command.slot = static_cast<std::uint8_t>(player.weapons.slot());
                command.objectHandling = command.crafting = command.right = command.throwHeld = false;
                const auto& heldConfig = player.weapons.equipped().config;
                if (player.weapons.slot() >= 4 || heldConfig.grenade || heldConfig.melee) command.left = false;
            } else {
                const auto previousFeet = player.controller.feet();
                const viewer::UndergrowthMotion shrubBefore{previousFeet, player.controller.bodyHeight(),
                    player.controller.config().radius, player.controller.grounded(), false};
                // Derive this from server-owned equipment and swing timing, never
                // from the client's movement request.
                command.movement.swingMovementScale = player.weapons.swingMovementScale(now);
                if (command.right && player.weapons.slot() < 3 && command.slot == player.weapons.slot() &&
                    !command.objectHandling && !command.crafting && !command.cancelInteraction &&
                    !player.weaponSwitch.pending() && !player.weaponReload.pending()) {
                    command.movement.run = false;
                    command.movement.swingMovementScale = viewer::aimingMovementScale;
                }
                auto movement = command.movement;
                if (const auto& use = player.context.vehicle; use.kind == viewer::VehicleUse::enter) {
                    movement.forward = use.walk.x;
                    movement.right = use.walk.y;
                }
                const auto landing = player.controller.update(tickSeconds / inputs, movement, *scene_.collision);
                if (!command.objectHandling && scene_.doors)
                    player.controller.pushObstacles(tickSeconds / inputs, command.movement, *scene_.collision, *scene_.doors);
                player.vitals.drown(player.controller.drowningDamage());
                if (viewer::receivePlayerLanding(player.vitals, landing))
                    player.controller.setMovementHealth(player.vitals.healthState());
                const auto& controller = player.controller;
                const bool running = command.movement.run && controller.stance() == viewer::PlayerStance::Standing;
                if (const auto event = player.undergrowth.update(tickSeconds / inputs, shrubBefore,
                        {controller.feet(), controller.bodyHeight(), controller.config().radius, controller.grounded(), running},
                        scene_.undergrowth))
                    noises.push_back(event->noise);
                playerVelocity = controller.solvedVelocity();
                // Backlogged commands split the tick evenly. Keep their mean
                // for incoming hits, and the current command for outgoing ones.
                tickVelocity += playerVelocity / float(inputs);
                for (const auto& noise : player.controller.noises()) {
                    noises.push_back(noise);
                    if (noise.kind == viewer::NoiseEvent::Kind::splash)
                        sounds_.emit(tick_,SoundKind::splash,id,noise.position);
                }
            }
            player.camera.setPosition(player.controller.eyePosition());
            player.camera.setRollDegrees(8.f * player.controller.lean());
            player.camera.setOrientation(command.movement.yawDegrees, command.pitch);
            if (consumed && command.removeMapMark)
                mapMarks_.erase(std::remove_if(mapMarks_.begin(), mapMarks_.end(), [&](const auto& mark) {
                    return mark.id == command.removeMapMark && mark.player!=0;
                }), mapMarks_.end());
            if (consumed && command.signal != SignalKind::None && tick_ >= player.nextSignalTick) {
                const auto target = command.signal == SignalKind::Backup ?
                    std::optional<glm::vec3>(player.controller.feet()) : signalRayTarget(*scene_.collision, player.camera);
                player.nextSignalTick = tick_ + signalCooldownTicks;
                if (target && command.signal == SignalKind::Mark) {
                    if (mapMarks_.size() == maxMapMarks) {
                        // Only player marks can be displaced by a new signal.
                        const auto oldest = std::find_if(mapMarks_.begin(), mapMarks_.end(),
                            [](const auto& mark) { return mark.player != 0; });
                        if (oldest != mapMarks_.end()) mapMarks_.erase(oldest);
                    }
                    if (mapMarks_.size() < maxMapMarks) mapMarks_.push_back({nextMapMark_++, id, *target});
                } else if (target) player.signals.push_back({id, command.signal, *target, tick_ + signalLifetimeTicks});
            }
            if (command.preserveEquippedSlot) {
                if (command.slot != player.weapons.slot()) command.left = command.right = command.throwHeld = false;
                command.slot = static_cast<std::uint8_t>(player.weapons.slot());
            }
            const auto& shortcuts = player.inventory.hotbar();
            const bool bound = !command.switchItem ||
                std::find(shortcuts.begin(), shortcuts.end(), command.switchItem) != shortcuts.end();
            const bool switchedWeapon = !command.preserveEquippedSlot && bound &&
                player.weaponSwitch.begin(player.weapons, player.inventory, *scene_.groundItems, player.camera,
                    *scene_.collision, command.slot, now, command.switchItem);
            if (switchedWeapon) {
                player.controller.setEquipmentMassKg(player.inventory.carriedMassKg());
                // A zero-duration switch must publish its target in the same
                // snapshot that acknowledges it. Otherwise it looks rejected.
                if (player.weaponSwitch.remaining(now) == 0) {
                    player.weaponSwitch.update(player.weapons, player.inventory, now);
                    player.triggerNeedsRelease |= command.left;
                    player.secondaryNeedsRelease |= command.right;
                }
            }
            const bool handlingMode = command.crafting || command.objectHandling || player.weapons.slot() == viewer::handlingSlot;
            const auto water = playerWater();
            if (water.wetChest() && viewer::soakCarriedCloth(player.inventory)) {
                player.controller.setEquipmentMassKg(player.inventory.carriedMassKg());
                player.weapons.syncAmmo(player.inventory);
            }
            if (water.submerged()) {
                player.weaponReload.cancel(player.weapons);
                command.reload = player.reloadRequested = false;
            }
            const bool weaponSubmerged = water.submerged() && !viewer::directionalMeleeSlot(player.weapons.slot()) &&
                player.weapons.slot() != viewer::punchSlot;
            if (player.controller.movementState().vault) {
                command.cancelInteraction = true;
                command.reload = player.reloadRequested = false;
            }
            const bool handling = !command.cancelInteraction && handlingMode && command.slot == player.weapons.slot() &&
                !player.weaponSwitch.pending() && !player.weaponReload.pending();
            player.interaction.setCraftingMode(command.crafting,scene_.groundItems.get());
            const auto handlingCamera = viewer::interactionCamera(player.camera,
                command.interactionDirection);
            const bool canAim = !command.interactionDirection ? !command.crafting : (
                viewer::validInteractionDirection(*command.interactionDirection) && glm::dot(*command.interactionDirection,player.camera.direction()) > 0);
            const bool leftAction = std::any_of(command.inventoryActions.begin(),command.inventoryActions.end(),[](const auto& action) {
                return action.kind == viewer::InventoryDragActionKind::HandGrabWorld || action.kind == viewer::InventoryDragActionKind::HandPickUp;
            });
            if (!handling) {
                player.handInventory.release(player.interaction, *scene_.groundItems, player.weapons);
            } else if (player.handInventory.active()) {
                for (const auto hand : {viewer::Hand::Left, viewer::Hand::Right, viewer::Hand::Throw}) {
                    if (hand == viewer::Hand::Left && !command.crafting) continue;
                    const bool held = hand == viewer::Hand::Left ? command.left : hand == viewer::Hand::Right ? command.right : command.throwHeld;
                    const bool wasHeld = hand == viewer::Hand::Left ? player.held.left : hand == viewer::Hand::Right ? player.held.right : player.held.throwHeld;
                    if (held && !wasHeld && canAim && !(hand == viewer::Hand::Left && leftAction))
                        player.interaction.press(hand, handlingCamera, *scene_.doors, *scene_.boxes,
                            *scene_.collision, now, player.vitals.attributes());
                    if (!held && wasHeld && hand != viewer::Hand::Left)
                        player.interaction.release(hand, handlingCamera, *scene_.doors, *scene_.boxes, *scene_.collision, now);
                }
                player.interaction.adjustDistance(command.gripScroll);
                if (!command.crafting || player.interaction.rotating()) player.interaction.moveGrip(command.drag.x, command.drag.y);
                player.interaction.update(handlingCamera, tickSeconds / inputs, *scene_.doors, *scene_.boxes,
                                           *scene_.collision, now);
                if (player.interaction.takeNailDriven())
                    player.handInventory.finishCraftingPlacement(player.interaction,*scene_.groundItems,player.weapons);
                player.handInventory.update(tickSeconds / inputs, handlingCamera, player.interaction,
                    *scene_.boxes, *scene_.groundItems, player.weapons, *scene_.collision);
            } else {
                for (const auto hand : {viewer::Hand::Left, viewer::Hand::Right, viewer::Hand::Throw}) {
                    const bool held = hand == viewer::Hand::Left ? command.left : hand == viewer::Hand::Right ? command.right : command.throwHeld;
                    const bool wasHeld = hand == viewer::Hand::Left ? player.held.left : hand == viewer::Hand::Right ? player.held.right : player.held.throwHeld;
                    if (!held && wasHeld && !(command.crafting && hand == viewer::Hand::Left))
                        player.interaction.release(hand, handlingCamera, *scene_.doors,
                        *scene_.boxes, *scene_.collision, now);
                    if (held && !wasHeld && !player.triggerNeedsRelease && canAim && !(hand == viewer::Hand::Left && leftAction)) {
                        player.interaction.press(hand, handlingCamera, *scene_.doors, *scene_.boxes,
                            *scene_.collision, now, player.vitals.attributes());
                        bool conflict = false;
                        for (const auto& [otherId, other] : players_) {
                            if (otherId == id) continue;
                            const auto prop = player.interaction.heldProp();
                            const auto door = player.interaction.grabbedDoor();
                            conflict |= prop && prop == other.interaction.heldProp();
                            conflict |= door && door == other.interaction.grabbedDoor();
                            const auto window=player.interaction.grabbedWindow();
                            conflict |= window && window==other.interaction.grabbedWindow();
                        }
                        if (conflict) player.interaction.cancel();
                        if (hand == viewer::Hand::Left) grabDoorFeedback(id, player, {});
                    }
                }
                player.interaction.adjustDistance(command.gripScroll);
                if (command.crafting) {
                    if (player.interaction.rotating()) player.interaction.moveGrip(command.drag.x,command.drag.y);
                } else player.interaction.look(player.camera, command.drag.x, command.drag.y);
                player.camera.setOrientation(command.movement.yawDegrees, command.pitch);
                player.interaction.update(handlingCamera, tickSeconds / inputs, *scene_.doors, *scene_.boxes,
                                           *scene_.collision, now);
                if (player.interaction.takeNailDriven())
                    player.handInventory.finishCraftingPlacement(player.interaction,*scene_.groundItems,player.weapons);
            }
            if (command.reload && !command.objectHandling && !command.crafting && !player.weaponSwitch.pending()) player.reloadRequested = true;
            if (player.reloadRequested && !player.weaponSwitch.pending() && !player.inventory.held() && player.pendingInventoryActions.empty()) {
                if (player.weaponReload.begin(player.weapons, player.inventory, now) && player.weapons.slot() < 4)
                    sounds_.emit(tick_, SoundKind::reload, id, player.camera.position(), static_cast<std::uint8_t>(player.weapons.slot()));
                player.reloadRequested = false;
            }
            // Resetting Weapons must not turn an already-held button into a new press.
            const bool handsBusy = player.controller.movementState().vault ||
                (seated && viewer::unarmedSlot(player.weapons.slot()));
            const bool guarding = command.guard && !command.cancelInteraction && !handlingMode &&
                player.weapons.slot() == viewer::punchSlot && !handsBusy && !player.weaponSwitch.pending() &&
                player.controller.grounded() && player.controller.stance() != viewer::PlayerStance::Prone;
            if ((player.held.objectHandling || player.held.crafting) && !command.objectHandling && !command.crafting && command.left)
                player.triggerNeedsRelease = true;
            if (consumed && !command.left) player.triggerNeedsRelease = false;
            if ((switchedWeapon || command.reload) && command.left && player.held.left) player.triggerNeedsRelease = true;
            if ((weaponSubmerged || handsBusy || guarding || player.weaponSwitch.pending() || player.weaponReload.pending() || player.reloadRequested) && command.left) player.triggerNeedsRelease = true;
            player.weapons.trigger(command.left && !handlingMode && !player.triggerNeedsRelease &&
                !player.weaponSwitch.pending() && !player.weaponReload.pending() && !player.reloadRequested);
            if (consumed && !command.right) player.secondaryNeedsRelease = false;
            if ((weaponSubmerged || handsBusy || guarding || handlingMode || command.cancelInteraction || player.weaponSwitch.pending() ||
                 player.weaponReload.pending() || player.reloadRequested) && command.right)
                player.secondaryNeedsRelease = true;
            player.weapons.secondaryTrigger(command.right && !handlingMode && !player.secondaryNeedsRelease, now);
            if (weaponSubmerged || handsBusy || guarding || command.cancelInteraction || handlingMode || player.weaponSwitch.pending() ||
                player.weaponReload.pending() || player.reloadRequested)
                player.weapons.cancelTrigger();
            const bool canKick = player.weapons.slot() == viewer::kickSlot && player.vitals.health() > 0 &&
                !handsBusy && !weaponSubmerged && !command.cancelInteraction && !handlingMode &&
                !player.weaponSwitch.pending() && !player.weaponReload.pending();
            if (!canKick) player.kick.cancel();
            // Accept before the next input can reload/switch weapons or change aim.
            const auto& config = player.weapons.equipped().config;
            player.body.follow(player.camera.position(),player.camera.direction(),
                player.weapons.slot() == viewer::punchSlot && !handsBusy && !handlingMode && !player.weaponSwitch.pending());
            viewer::setPlayerGuard(player.body, guarding, player.controller.exertion().stamina, player.vitals.healthState());
            const bool canThrow = !config.grenade || scene_.grenades->canThrow(player.camera.position(), *scene_.collision, config.grenade->kind);
            if (!canThrow) {
                player.weapons.cancelTrigger();
                player.triggerNeedsRelease |= command.left;
            }
            if (!seated && player.weapons.slot() == viewer::craftedSlot && player.weapons.craftedItem()) {
                if (consumed) player.weapons.craftedMelee().drag(command.drag);
                const float cost = player.weapons.updateCraftedAttack(player.weapons.craftedMelee(), now,
                    water.meleeSpeed(), player.controller.exertion(), std::uint32_t(command.sequence));
                if (cost > 0) {
                    player.controller.spendCombatStamina(cost);
                    ++player.shots;
                }
                player.craftedCombat.update(player.weapons.craftedMelee(), *player.weapons.craftedItem(), player.camera,
                    now, now, *scene_.collision, &scene_.zombies, &scene_.dogs, playerVelocity, id);
            }
            if (!seated && player.weapons.slot() == viewer::axeSlot) {
                if (consumed) player.weapons.axe().drag(command.drag);
                if (player.weapons.axe().update(now,water.meleeSpeed())) ++player.shots;
                player.axeCombat.update(player.weapons.axe(), player.camera, now, now,
                    *scene_.collision, &scene_.zombies, &scene_.dogs, player.weapons.meleeItem(), playerVelocity);
            }
            if (!seated && player.weapons.slot() == viewer::swordSlot) {
                if (consumed) player.weapons.sword().drag(command.drag);
                if (player.weapons.sword().update(now,water.meleeSpeed())) ++player.shots;
                player.swordCombat.update(player.weapons.sword(), player.camera, now, now,
                    *scene_.collision, &scene_.zombies, &scene_.dogs, player.weapons.meleeItem(), playerVelocity);
            }
            if (consumed && player.body.enabled())
                player.weapons.dragPunch(command.drag);
            if (viewer::spraySlot(player.weapons.slot()) && (player.vitals.health()<=0 || seated)) player.weapons.cancelTrigger();
            if (const auto hiss=player.spray.update(player.weapons,player.inventory,*scene_.collision,
                    scene_.paint,player.camera.position(),player.camera.direction(),tickSeconds/inputs))
                noises.push_back(*hiss);
            const auto firingSlot = player.weapons.slot();
            if (canThrow && player.weapons.fireAttempt(now, player.inventory, player.weaponReload, [&](float throwPower, float massKg) {
                    if (player.weapons.slot() == viewer::kickSlot) {
                        if (!consumed || !canKick) return false;
                        return player.kick.start(player.controller, player.controller.movementState(), now,
                            player.camera.pitchDegrees(), playerGaits_, {*scene_.collision, &scene_.floorplans->stairs()});
                    }
                    if (config.grenade) {
                        try {
                            return scene_.grenades->throwFrom(player.camera.position(), player.camera.direction(),
                                playerVelocity, now, *config.grenade, massKg, *scene_.collision, throwPower);
                        } catch (const std::runtime_error& error) {
                            // throwFrom removes partially registered bodies on failure.
                            std::cerr << "Cancelled throw for player " << id << ": " << error.what() << '\n';
                            return false;
                        }
                    }
                    if (player.weapons.slot() != viewer::punchSlot)
                        return consumed && validFirearmReport(scene_, player, command);
                    const auto style = player.weapons.punchStyle();
                    if (!consumed || !player.body.canPunch(style)) return false;
                    // Start before a later queued command can switch or disable
                    // the body. Refresh shared aim surfaces before accepting.
                    melee_.prepare(bodies.data(), bodies.size(), &scene_.zombies, now);
                    return viewer::startPlayerPunch(player.controller, player.body, melee_, player.camera.direction(),
                                                    *scene_.collision, style, player.vitals.healthState(), std::uint32_t(command.sequence));
                }) == viewer::WeaponFireResult::fired) {
                ++player.shots;
                if (firingSlot == viewer::punchSlot) {
                    player.punchSequence = command.sequence;
                    player.punchTick = tick_;
                }
                if (firingSlot < 4)
                    sounds_.emit(tick_, SoundKind::shot, id, shotMuzzlePosition(player, command),
                                 static_cast<std::uint8_t>(firingSlot));
                if (!config.grenade && !viewer::unarmedSlot(firingSlot))
                    shots.push_back({player.camera.position(), viewer::weaponShotDirections(config,
                        viewer::inaccurateShotDirection(player.camera.direction(), command.firearmShot->aimOffsetDegrees)),
                        config.caliber, *command.firearmShot, id});
            }
            player.held = command;
        }
        if (player.weapons.slot() == viewer::kickSlot) {
            const auto contact = player.kick.update(now, player.controller.movementState(),
                {*scene_.collision, &scene_.floorplans->stairs()}, &scene_.zombies, now, id);
            if (contact && contact->hit) sounds_.impact(tick_, contact->impact());
            else if (contact) sounds_.emit(tick_, SoundKind::punchAir, id, contact->point);
        }
        player.interaction.updateGripStrength(player.vitals.healthState());
        scene_.doors->activateNear(player.controller.feet());
        player.velocity = tickVelocity;
    }
    for (auto& [id,player] : players_) {
        if (!player.playing()) continue;
        (void)id;
        if (player.body.enabled()) physicsScene_.ensureNear(player.camera.position()-glm::vec3(3),player.camera.position()+glm::vec3(3));
    }
    physicsScene_.prepare(*scene_.boxes);
    scene_.groundItems->prepare(physicsScene_,scene_.doors.get());
    stakes_.setAnimationSeconds(now);
    scene_.grenades->prepare(physicsScene_, *scene_.doors);
    for (std::size_t i = 0; i < scene_.boxes->count(); ++i)
        if (scene_.boxes->active(i)) scene_.doors->activateNear(scene_.boxes->pose(i).center, 8);
    for (const auto id : scene_.zombies.ragdollIds()) scene_.doors->activateNear(glm::vec3(scene_.zombies.instances[id].transform[3]));
    scene_.zombies.prepareAttackPhysics(physicsScene_, scene_.doors.get());
    scene_.zombies.prepareScenePhysics(physicsScene_);
    scene_.dogs.prepareFetchPhysics(physicsScene_,scene_.doors.get());
    scene_.zombies.prepareWoundPhysics(tickSeconds, now, &physicsScene_);
    scene_.physics->step(tickSeconds, [&](float seconds) {
        fallen_.prepare(physicsScene_);
        for (auto& entry : players_) if (entry.second.playing()) entry.second.fall.prepare(physicsScene_);
        scene_.dogs.prepareRagdolls(physicsScene_,scene_.doors.get());
        scene_.vehicles->beforeStep(seconds, &scene_.collision->water());
        viewer::prepareVehicleScene(*scene_.vehicles, physicsScene_);
        for (const auto i : scene_.vehicles->simulatedCars()) {
            scene_.doors->activateNear(scene_.vehicles->pose(i).chassis.center, 10);
        }
        zombieDoors_.prepare(*scene_.doors, scene_.zombies, *scene_.collision,
                             scene_.boxes.get(), &scene_.groundItems->collisionBodies());
        melee_.prepare(bodies.data(),bodies.size(),&scene_.zombies,now);
        for (const auto& player : bodies) player.body.beforeStep(seconds);
        vehicleZombies_.capture(*scene_.vehicles);
    }, [&](float seconds) {
        scene_.dogs.updateRagdolls(scene_.model.boundsMin.y-10.f);
        vehicleZombies_.resolve(*scene_.vehicles,scene_.zombies,*scene_.collision,seconds,now);
        zombieDoors_.resolve(scene_.zombies, now);
        melee_.finish(bodies.data(),bodies.size(),&scene_.zombies,now);
        for (auto& [id, player] : players_) {
            if (!player.playing()) continue;
            if (player.fall.active()) {
                player.fall.finish(seconds,player.controller,player.vitals,*scene_.collision);
                player.velocity = player.fall.active() ? player.fall.velocity() : glm::vec3(0);
                player.camera.setPosition(player.controller.eyePosition());
            }
            auto& body = player.body;
            const auto prior = body.outcomeEvents();
            body.afterStep();
            if (body.outcomeEvents() == prior) continue;
            if (body.outcome() == viewer::PunchOutcome::miss)
                sounds_.emit(tick_, SoundKind::punchAir, id, body.outcomePosition());
            else {
                if (body.outcome() == viewer::PunchOutcome::obstacle) ++player.combatFeedback.deflections;
                sounds_.impact(tick_, viewer::punchImpact(body));
            }
        }
    });
    for (auto& [id, player] : players_) {
        if (!player.playing()) continue;
        vehicleSeats_.updateSeat(id, player.controller, player.camera);
        player.punchHistory.record(tick_, player.body.pose());
        const auto car = vehicleSeats_.car(id);
        if (car != noVehicle) player.velocity = scene_.vehicles->velocity(car);
    }
    if (race_) race_->update(now, vehicleSeats_);
    for (const auto& noise : scene_.grenades->update(now, *scene_.collision, &scene_.zombies, now, scene_.vehicles.get()))
        emitNoise(noise, now);
    for (const auto& noise : scene_.doors->takeNoises()) emitNoise(noise, now);
    scene_.groundItems->removeBelow(scene_.model.boundsMin.y - 10.f);
    scene_.boxes->retireBelow(scene_.model.boundsMin.y - 10.f);
    scene_.zombies.synchronizePhysics();
    for (const auto& noise : noises) {
        emitNoise(noise, now);
    }
    for (const auto& shot : shots) {
        emitNoise({shot.origin,110}, now);
        // Use the weapon and aim captured when this command actually fired.
        tracePelletImpacts(*scene_.collision,shot.origin,shot.directions,shot.report,std::uint32_t(tick_),
            [&](viewer::BuildingHit hit) { bulletHistory_.add(hit,shot.shooter,tick_); });
        for (const auto& report : shot.report.hits)
            scene_.zombies.applyReportedShot(report.hit, shot.origin, shot.directions[report.pellet],
                                            now, *scene_.collision, shot.caliber, shot.report.predictedMist ? shot.shooter : 0);
        for (const auto& report : shot.report.dogHits) {
            // Dog reports contain an ID only. Use the authoritative torso height.
            const auto point = glm::vec3(scene_.dogs.instances[report.dog].root[3]) + glm::vec3(0,.4f,0);
            if (!scene_.collision->water().stopsShot(shot.origin,point))
                scene_.dogs.damage(report.dog, shot.caliber == viewer::ShotCaliber::high ? .2f : .1f,
                    shot.directions[report.pellet]*(shot.caliber == viewer::ShotCaliber::high ? 6.f : 3.f));
        }
    }
    // Include panes broken by this tick's shots as well as melee and physics.
    auto& impacts = scene_.physics->impacts();
    if (auto* windows = scene_.collision->windows())
        for (auto point : windows->takeBreaks()) impacts.glassBreak(point);
    for (const auto& impact : impacts.take()) sounds_.impact(tick_, impact.sound);
    for (const auto& noise : impacts.takeNoises()) emitNoise(noise, now);
    for (const auto& reaction : scene_.zombies.takeReactionEvents())
        sounds_.emit(tick_, reaction.chase ? SoundKind::chase : SoundKind::heard,
                     static_cast<std::uint32_t>(reaction.zombie), reaction.position);
    if (birds_.active()) {
        std::vector<viewer::BirdFlockPlayer> birdPlayers;
        for (const auto& [id,player]:players_) if (player.playing())
            birdPlayers.push_back({player.controller.feet(),player.controller.bodyHeight(),player.controller.bodyRadius(),
                player.vitals.health()>0 && vehicleSeats_.car(id)==noVehicle, player.controller.collisionBox(),id});
        const auto birdHits=birds_.step(birdPlayers);
        std::size_t birdPlayer=0;
        for (auto& [id,player]:players_) {
            if (!player.playing()) continue;
            (void)id;
            if (viewer::receiveBirdHits(player.vitals, player.controller, player.body, birdHits[birdPlayer++]))
                player.controller.setMovementHealth(player.vitals.healthState());
        }
    }
    beginSleep(now);
    for (auto& [id, player] : players_) {
        if (!sleepPlan_.state().guarding(id)) { player.sleepWatch.reset(); continue; }
        if (player.vitals.health() <= 0 || player.vitals.damageEvents() != player.sleepDamageEvents) continue;
        const auto sighting = player.sleepWatch.update(scene_.zombies, *scene_.collision,
            player.controller.feet(), player.controller.eyePosition(), now, scene_.dayNight.hourAt(worldSeconds));
        if (!sighting) continue;
        const auto angles = viewer::sleepGuardLookAngles(player.controller.eyePosition(), sighting->head);
        player.camera.setOrientation(angles.x, angles.y);
        player.held.movement.yawDegrees = angles.x; player.held.pitch = angles.y;
        sleepPlan_.guardSpotted({id, player.characterName, sighting->bearing, sighting->head}, now);
    }
    for (const auto& [id, player] : players_) {
        if (!sleepPlan_.state().inSleepSession(id)) continue;
        const auto car = vehicleSeats_.car(id);
        const bool waterThreat = car != noVehicle ? scene_.vehicles->pose(car).water.fill > 0 :
            player.controller.water().swimming || player.controller.mouthSubmerged(*scene_.collision);
        if (player.vitals.health() <= 0 || player.vitals.damageEvents() != player.sleepDamageEvents)
            sleepPlan_.wake(viewer::SleepWakeReason::Damage, now);
        else if (waterThreat ||
                 (sleepPlan_.state().asleep(id) &&
                  viewer::sleepThreatNearby(&scene_.zombies, player.controller.feet(), sleepThreatCandidates_)))
            sleepPlan_.wake(viewer::SleepWakeReason::Threat, now);
    }
    if (arena_) {
        std::vector<ArenaPlayer> participants;
        for (const auto& [id,player] : players_) {
            (void)id;
            participants.push_back({player.controller.feet(),player.vitals.health()>0});
        }
        arena_->update(participants);
    }
    // Publish restored ground placement in the first awake snapshot.
    scene_.zombies.setSleepTravel(sleepPlan_.state().rate() > 1, *scene_.collision);
    if (missionOptions_.enabled) updateMission();
}
std::optional<BirdFrame> World::birdFrame(std::uint32_t id) const {
    return birds_.frame(players_.at(id).birdTick);
}
void World::birdFrameSent(std::uint32_t id, std::uint64_t tick) { players_.at(id).birdTick=tick; }
void World::requestBirdCheckpoint(std::uint32_t id) { players_.at(id).birdTick.reset(); }
// Solve once from the same authoritative movement sample as the AI targets.
// The death handoff uses the same solver with the final movement sample.
viewer::PlayerPalette World::advancePlayerPose(std::uint32_t id, ServerPlayer& p) {
    if (p.fall.active()) {
        p.gait.reset();
        return viewer::physicalPalette(p.fall.pose().parts);
    }
    const auto state = playerPoseState(id, p);
    if (const auto fixed = physicalOrSeatedPose(state, scene_.vehicles.get(), seatFits_)) {
        p.gait.reset();
        return *fixed;
    }
    const viewer::PlayerGround ground(*scene_.collision, &scene_.floorplans->stairs());
    const PlayerPoseSources sources{scene_.vehicles.get(), scene_.boxes.get(), scene_.groundItems.get()};
    if (!p.gait) p.gait = std::make_unique<viewer::PlayerLocomotion>(playerGaits_);
    p.gait->update(tickSeconds, poseMovement(state, sources.vehicles), ground);
    viewer::PlayerUpperBody upper;
    return locomotionPalette(state, p.gait->pose(), upper, ground, sources, 0, true, {});
}

PlayerState World::playerPoseState(std::uint32_t playerId,const ServerPlayer& player) const {
    const auto& weapon = player.weapons.equipped();
    PlayerState state{playerId, player.resolved, player.vitals.health(), player.controller.movementState(),
        player.camera.yawDegrees(), player.camera.pitchDegrees(), static_cast<std::uint8_t>(player.weapons.slot()),
        static_cast<std::uint32_t>(weapon.loaded), static_cast<std::uint32_t>(weapon.reserve), player.shots,
        viewer::SimulationClock::instance().seconds() < weapon.readyAt, vehicleSeats_.car(playerId), vehicleSeats_.seat(playerId),
        player.body.presentationPose(player.vitals.healthState()),
        static_cast<float>(player.weaponSwitch.remaining(viewer::SimulationClock::instance().seconds())),
        player.weaponSwitch.timing() ? static_cast<float>(player.weaponSwitch.timing()->total()) : 0.f,
        static_cast<float>(player.weaponReload.remaining(viewer::SimulationClock::instance().seconds())),
        static_cast<float>(player.weaponReload.duration()), {}, bool(player.inventory.held()) || !player.pendingInventoryActions.empty(), {}};
    if (player.fall.active())
        state.physical = std::make_shared<viewer::PhysicalPlayerPose>(player.fall.pose());
    if (state.vehicle != noVehicle) {
        const auto& access = vehicleSeats_.access(playerId);
        state.vehicleClimb = access.climb;
        state.vehicleStrike = access.strike;
        state.driving = access.driving;
    }
    if (player.weapons.slot() == viewer::kickSlot)
        state.kick = player.kick.pose(viewer::SimulationClock::instance().seconds());
    state.handInventoryActive = player.handInventory.active();
    state.grip = viewer::playerGrip(player.interaction, *scene_.boxes, *scene_.groundItems);
    state.holdingProp = state.grip.has_value() || player.interaction.settingGrip();
    return state;
}
Snapshot World::snapshot(std::uint32_t id) {
    auto& observer = players_.at(id);
    Snapshot s; s.tick = tick_;
    if (campaign_) s.campaignTick = checkpoint_.elapsedTicks;
    if (missionOptions_.enabled) { s.missionRevision=missionRevision_; s.missionAttempt=missionAttempt_; }
    s.fallen=fallen_.nearby(observer.controller.feet());
    s.sleepPlan = sleepPlan_.state();
    s.mapMarks = mapMarks_;
    s.sounds = sounds_.forListener(tick_, id, observer.camera.position());
    s.grenades = scene_.grenades->poses();
    s.explosions = scene_.grenades->explosions(viewer::SimulationClock::instance().seconds());
    s.molotovImpacts = scene_.grenades->molotovImpacts(viewer::SimulationClock::instance().seconds());
    s.bloodMist = scene_.zombies.bloodMist().recent(viewer::SimulationClock::instance().seconds(), id,
                                                     &scene_.collision->water());
    s.bloodSpurts = scene_.zombies.bloodSpurts().recent(viewer::SimulationClock::instance().seconds());
    for (const auto& [playerId, player] : players_) {
        if (!player.deployed && playerId!=id) continue;
        s.signals.insert(s.signals.end(), player.signals.begin(), player.signals.end());
        s.players.push_back(playerPoseState(playerId,player));
        if (player.playing() && player.weapons.slot() < 3 && player.held.slot == player.weapons.slot() &&
            s.players.back().vehicle == noVehicle && !player.held.objectHandling && !player.held.crafting &&
            !player.weaponSwitch.pending() && !s.players.back().movement.vault)
            s.players.back().firearm = player.held.firearm;
        s.players.back().spraying = player.playing() && viewer::spraySlot(player.weapons.slot()) && player.spray.active();
        s.players.back().damageEvents = player.vitals.damageEvents();
        if (s.players.back().melee.enabled) {
            s.players.back().punchSequence = player.punchSequence;
            s.players.back().punchSamples = player.punchHistory.samples(tick_);
            s.players.back().punchTick = player.punchTick;
        }
        s.players.back().combatFeedback = player.combatFeedback;
        s.players.back().combatFeedback.meleeHits = player.swordCombat.hitEvents() + player.axeCombat.hitEvents() +
            player.craftedCombat.hitEvents() + player.body.hitEvents() + player.kick.hitEvents();
        s.players.back().attributes = player.vitals.attributes();
        if (race_) s.players.back().race = race_->progress(playerId);
        if (arena_) s.players.back().arena = arena_->progress();
        s.players.back().sword = viewer::directionalMeleeSlot(player.weapons.slot()) ?
            player.weapons.directionalMelee().pose(viewer::SimulationClock::instance().seconds()) : viewer::SwordPose{};
        if (player.weapons.slot() == viewer::craftedSlot) {
            auto& state = s.players.back();
            state.equippedItem = player.weapons.equipped().itemId;
            if (playerId != id || state.inventoryDragging)
                state.visibleCrafted = viewer::captureCraftedItem(player.inventory.items().at(state.equippedItem));
        }
        s.players.back().swordSampleSeconds = static_cast<float>(viewer::SimulationClock::instance().seconds());
        s.players.back().flashlight = player.held.flashlight && !viewer::equippedTorchItem(player.weapons,player.inventory);
        s.players.back().handAccessRemaining = static_cast<float>(player.handInventory.remaining());
        s.players.back().handStoreRejections = player.handInventory.rejectedStores();
        // IDs remain explicit as players acquire additional stack instances.
        for (const auto& [itemId, item] : player.inventory.items())
            if (item.inventory().stackable) {
                s.players.back().ammoQuantities.push_back(static_cast<std::uint32_t>(player.inventory.quantity(itemId)));
                s.players.back().ammoItemIds.push_back(itemId);
            }
        if (!s.players.back().inventoryDragging)
            for (const auto& [itemId, item] : player.inventory.items()) {
                (void)item;
                s.players.back().inventoryPlacements.push_back(player.inventory.placements().at(itemId));
            }
    }
    for (auto& state : s.players) if (state.id == id) {
        state.medical = observer.vitals.healthState();
        state.equippedItem = observer.weapons.equipped().itemId;
        if (!state.inventoryDragging) state.inventoryState = captureInventory(observer.inventory, &observer.weapons);
        for (const auto& entry : observer.inventory.placeholders()) {
            state.ammoItemIds.push_back(entry.first);
            state.ammoQuantities.push_back(0);
        }
    }
    s.groundItems = captureGround(*scene_.groundItems, observer.controller.feet());
    for (const auto& drop:scene_.groundItems->liquidDrops())
        if (glm::distance(drop.center,observer.controller.feet())<100) s.liquidDrops.push_back(drop);
    for (const auto& stain:scene_.groundItems->liquidStains())
        if (glm::distance(stain.point,observer.controller.feet())<100) s.liquidStains.push_back(stain);
    for (const auto& grip : scene_.groundItems->gripPreviews())
        if (glm::distance(observer.camera.position(),grip.position)<80) s.gripPreviews.push_back(grip);
    const auto& bindings = scene_.groundItems->bindingLines();
    for (std::size_t index=0;index+1<bindings.size() && s.bindingLines.size()+2<=maxBindingLineVertices;index+=2) {
        const auto from=bindings[index], to=bindings[index+1];
        const auto segment=to-from;
        const auto lengthSquared=glm::dot(segment,segment);
        const float along=lengthSquared>0 ? std::clamp(glm::dot(observer.controller.feet()-from,segment)/lengthSquared,0.f,1.f) : 0;
        if (glm::distance(observer.controller.feet(),from+along*segment)>80) continue;
        s.bindingLines.push_back(from); s.bindingLines.push_back(to);
    }
    auto view = observer.replicationView.value_or(ReplicationView{});
    if (!observer.replicationView || glm::distance(view.eye, observer.camera.position()) > 30.f) {
        view.eye = observer.camera.position();
        view.yaw = observer.camera.yawDegrees();
        view.pitch = observer.camera.pitchDegrees();
    }
    // The player's attributes are authoritative. A stale or custom client view
    // must not retain the old 180 m cutoff or suppress a newly recovered range.
    // Replication applies the reported scope FOV to this unscoped distance.
    view.maxDistance = viewer::eyesightRenderSettings(observer.vitals.attributes(), std::sqrt(3.f)).invisibleDistance;
    return observer.replication.snapshot(scene_, observer.controller.feet(), std::move(s), view, &bulletHistory_, id);
}
std::optional<DogFrame> World::nextDogs(std::uint32_t id) const {
    return players_.at(id).replication.nextDogs(scene_,tick_);
}
void World::dogsSent(std::uint32_t id, const DogFrame& frame) {
    players_.at(id).replication.dogsSent(frame);
}
std::optional<CorpsePose> World::nextPose(std::uint32_t id) const {
    return players_.at(id).replication.nextPose(scene_);
}
void World::poseSent(std::uint32_t id, const CorpsePose& pose) {
    players_.at(id).replication.sent(pose);
}
void World::acknowledgePose(std::uint32_t id, const PoseAck& ack) {
    players_.at(id).replication.acknowledge(ack);
}
std::optional<ZombieSetups> World::nextSetups(std::uint32_t id) const {
    return players_.at(id).replication.nextSetups(scene_);
}
void World::setupsSent(std::uint32_t id, const ZombieSetups& setups) {
    players_.at(id).replication.setupsSent(setups);
}
void World::acknowledgeSetups(std::uint32_t id, const ZombieSetupAck& ack) {
    players_.at(id).replication.acknowledgeSetups(ack);
}
} // namespace multiplayer
