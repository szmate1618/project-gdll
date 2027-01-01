#include "world.hpp"
#include "inventory/pickup_placement.hpp"
#include "inventory_state.hpp"
#include "player_fall_pose.hpp"
#include "simulation_clock.hpp"
#include "window_layer.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

namespace multiplayer {
namespace {
// Disk deadlines use the clock of a freshly opened world (zero). The live
// checkpoint keeps ticking, including for operators who already withdrew.
void rebaseWeaponCooldowns(CampaignCheckpoint& state,const viewer::Weapons& definitions,
                           double fromSeconds,double toSeconds) {
    const auto rebase=[&](std::size_t slot,auto readyAt) -> double {
        if (!std::isfinite(readyAt) || readyAt<0) throw std::runtime_error("Invalid campaign weapon deadline");
        const double interval=definitions.state(slot).config.shotIntervalSeconds;
        // A deadline more than one shot ahead belongs to a previous session.
        // Compare in the record's precision (ground records use floats).
        using Seconds=decltype(readyAt);
        if (readyAt<=static_cast<Seconds>(fromSeconds) || readyAt>static_cast<Seconds>(fromSeconds+interval))
            return 0;
        return toSeconds+std::min(readyAt-fromSeconds,interval);
    };
    for (auto& [key,op]:state.operators)
        for (auto& item:op.inventory.items)
            if (auto& gun=item.weapon) gun->readyAt=rebase(gun->slot,gun->readyAt);
    for (auto& item:state.ground)
        if (item.slot!=255) item.readyAt=rebase(item.slot,item.readyAt);
}
}
CampaignCheckpoint World::restoreCheckpoint(const std::vector<std::uint8_t>& image) const {
    auto state=decodeCheckpoint(image);
    if (!image.empty() && state.fingerprint!=scene_.fingerprint)
        throw std::runtime_error("Campaign checkpoint belongs to a different world configuration");
    rebaseWeaponCooldowns(state,scene_.initialWeapons,0,viewer::SimulationClock::instance().seconds());
    return state;
}
void World::deployOperator(std::uint32_t id,ServerPlayer& player) {
    const auto key=player.key();
    const auto saved=checkpoint_.positions.find(key);
    std::vector<const viewer::FPSController*> deployed;
    std::set<std::string> activeKeys;
    for (const auto& [otherId,other]:players_) if (otherId!=id && other.deployed) {
        deployed.push_back(&other.controller);
        activeKeys.insert(other.key());
    }
    if (saved!=checkpoint_.positions.end()) {
        const auto& position=saved->second;
        if (position.vehicle!=noVehicle && vehicleSeats_.tryAssign(id,position.vehicle,position.seat,
                position.driving,player.controller,player.camera)) return;
        if (scene_.floorplans->unloadedInterior(position.feet)) {
            scene_.floorplans->loadRequired({position.feet});
            interiors_.activate(*scene_.floorplans,*scene_.groundItems,*scene_.boxes,scene_.initialInventory);
            scene_.zombies.activateInteriors(*scene_.floorplans);
            fallen_.activate(scene_.physics,*scene_.floorplans);
        }
        if (campaign_->restorePosition(player.controller,position.feet,deployed)) return;
    }

    // Ignore stale checkpoint positions for operators already in the field.
    std::vector<glm::vec3> returnPoints;
    for (const auto& [owner,position]:checkpoint_.positions)
        if (owner!=key && !activeKeys.count(owner)) returnPoints.push_back(position.feet);

    // A retry reuses the team's existing starts. A newcomer joining a live
    // or paused field gets an untouched location when one is available.
    const bool returning=saved!=checkpoint_.positions.end();
    const bool joining=!returning && (missionRunning_ || !checkpoint_.positions.empty());
    const auto slot=campaign_->placeAtStart(player.controller,deployed,returnPoints,joining);
    if (returning) return; // A fallback position alone must never activate a start.
    const auto spawn=campaign_->spawn(slot,!checkpoint_.operators.count(key),[&] {
        // The initial roster commits as a batch. Persist late arrivals' IDs
        // before adding anything to the already live world.
        if (missionRunning_)
            CampaignSaves(missionOptions_.campaignDirectory).recordItems(*campaignRun_,campaign_->lastItemId());
    });
    if (spawn.equipped) {
        const auto& item=*spawn.equipped;
        const auto storage=viewer::pickupPlacement(player.inventory,item,0);
        if (!storage || !player.inventory.insert(item,0,*storage) || !player.weapons.equipCrafted(item))
            throw std::runtime_error("Cannot equip campaign starting item: "+item.prototype());
        player.inventory.assignPickupShortcut(item);
    }
}
void World::loadOperator(ServerPlayer& p) {
    p.vitals={};
    p.weapons=scene_.initialWeapons;
    p.inventory=scene_.initialInventory;
    const auto found=checkpoint_.operators.find(p.key());
    if (found==checkpoint_.operators.end()) return;
    const auto& saved=found->second;
    p.vitals=viewer::PlayerVitals::restore(saved.health,saved.damageEvents);
    if (!applyInventory(p.inventory,scene_.initialInventory,saved.inventory))
        throw std::runtime_error("Invalid saved operator inventory");
    std::map<viewer::ItemId,viewer::WeaponItem> magazines;
    for (const auto& entry:saved.inventory.items)
        if (entry.weapon) magazines.emplace(entry.id,*entry.weapon);
    p.weapons.synchronizeOwnership(p.inventory,viewer::punchSlot,0,{},magazines);
    if (saved.inHand) p.weapons.equipCrafted(viewer::restoreCraftedItem(*saved.inHand));
}
void World::storeOperator(std::uint32_t id,ServerPlayer& p) {
    auto& saved=checkpoint_.operators[p.key()];
    saved.health=p.vitals.healthState();
    saved.damageEvents=p.vitals.damageEvents();
    saved.inventory=captureInventory(p.inventory,&p.weapons);
    saved.inHand.reset();
    if (const auto* item=p.weapons.craftedItem(); item && !p.inventory.find(item->id()))
        saved.inHand=viewer::captureCraftedItem(*item);
    if (p.vitals.health()<=0) {
        checkpoint_.positions.erase(p.key());
        return;
    }
    auto& position=checkpoint_.positions[p.key()];
    position={p.controller.feet()};
    const auto car=vehicleSeats_.car(id);
    const auto seat=vehicleSeats_.seat(id);
    if (car!=noVehicle && seat!=viewer::vehicleTrunk && !vehicleSeats_.access(id).climb) {
        // A teammate may have taken this seat after its previous occupant
        // retreated. Only the current occupant can reclaim it on reload.
        for (auto& [key,previous]:checkpoint_.positions)
            if (previous.vehicle==car && previous.seat==seat) previous={previous.feet};
        position.vehicle=car;
        position.seat=seat;
        position.driving=vehicleSeats_.access(id).driving;
    }
}
void World::releaseRagdoll(std::uint32_t id,ServerPlayer& p) {
    OperatorBody body;
    body.appearance=p.appearance;
    body.parts=p.fall.active() ? p.fall.pose().parts : viewer::physicalParts(advancePlayerPose(id,p));
    fallen_.add(scene_.physics,body,p.velocity);
}
void World::dropOperator(std::uint32_t player,ServerPlayer& p) {
    // HandInventory::release has already unreserved any physical prop and
    // removed its inventory reservation. Guns and hotbar slots reference the
    // same physical items by ID. Only a loose crafted item can be additional.
    const auto* seat=vehicleSeats_.cabinSeat(player);
    std::size_t n=0;
    const auto drop=[&](const viewer::Item& item,int quantity,std::optional<viewer::WeaponItem> magazine) {
        const auto offset=glm::vec3((int(n%4)-1.5f)*.2f,.45f+.08f*(n/16),(int(n/4%4)-1.5f)*.2f);
        scene_.groundItems->addDropped(item,quantity,magazine,p.controller.feet()+offset,*scene_.collision,seat);
        ++n;
    };
    for (const auto& [id,item]:p.inventory.items()) {
        const int quantity=item.inventory().stackable ? p.inventory.quantity(id) : 0;
        if (!item.inventory().stackable || quantity) drop(item,quantity,p.weapons.carriedWeapon(id));
    }
    if (const auto* item=p.weapons.craftedItem(); item && !p.inventory.find(item->id())) drop(*item,0,{});
    p.weapons=scene_.initialWeapons;
    p.inventory=scene_.initialInventory;
}
void World::withdraw(std::uint32_t id) {
    auto& p=players_.at(id);
    if (!p.deployed) return;
    // Sample before releasing the grip, resetting the fall or leaving the seat.
    if (p.vitals.health()<=0) releaseRagdoll(id,p);
    p.gait.reset();
    p.handInventory.release(p.interaction,*scene_.groundItems,p.weapons);
    p.inventoryDrag.cancel();
    p.pendingInventoryActions.clear();
    p.weaponReload.cancel(p.weapons);
    p.weaponSwitch={};
    p.interaction.cancel();
    p.context={};
    p.body.follow(p.camera.position(),p.camera.direction(),false);
    sleepPlan_.leave(id,viewer::SimulationClock::instance().seconds());
    p.weapons.cancelTrigger();
    p.deployed=p.missionReady=p.choosingVictory=false;
    p.pending.clear(); p.held={}; p.started=false;
    if (p.vitals.health()<=0) dropOperator(id,p);
    p.fall.reset();
    storeOperator(id,p);
    vehicleSeats_.leave(id);
}

void World::restoreEnvironment() {
    fallen_.restore(scene_.physics,checkpoint_.fallen,*scene_.floorplans);
    interiors_.restoreFurniture(checkpoint_.furnishedBuildings,checkpoint_.furnishedApartments);
    for (const auto& box:checkpoint_.boxes) {
        if (box.id!=scene_.boxes->count()) throw std::runtime_error("Invalid saved box ID");
        const viewer::BoxPose pose{box.id,box.center,box.halfExtents,box.rotation};
        if (box.removed) scene_.boxes->addInactive(pose);
        else if (const auto building=scene_.floorplans->unloadedInterior(box.center))
            scene_.boxes->addInactive(pose,*building);
        else {
            scene_.boxes->add(box.center,box.halfExtents*2.f);
            scene_.boxes->setPose(box.id,box.center,box.rotation);
        }
    }
    for (const auto& d:checkpoint_.doors) {
        scene_.doors->setRestraint(d.id,{d.maxFlexMeters,d.restraintBroken});
        if (scene_.doors->present(d.id)) scene_.doors->setAngle(d.id,d.angle);
    }
    if (auto* windows=scene_.collision->windows())
        for (const auto& window:checkpoint_.windows) windows->apply(window);
    for (const auto& s:checkpoint_.vehicles) {
        if (s.id>=scene_.vehicles->count()) throw std::runtime_error("Missing campaign vehicle");
        auto pose=scene_.vehicles->pose(s.id);
        pose.chassis.center=s.chassis.center;
        pose.chassis.rotation=s.chassis.rotation;
        pose.damage.bits=s.damage;
        pose.panels=s.panels;
        pose.water={s.cabinFill,s.stalled};
        for (std::size_t i=0;i<pose.wheels.size();++i)
            pose.wheels[i]=glm::translate(glm::mat4(1),s.wheels[i].center)*glm::mat4_cast(s.wheels[i].rotation);
        scene_.vehicles->resetParked(s.id,pose);
        scene_.vehicles->setRadioOn(s.id,s.radioOn);
    }
}
bool World::saveCampaign(bool advance) {
    // A held item can temporarily exist both in storage and as a reserved
    // body. Never combine a stale inventory with a newer world snapshot.
    saveDeferred_=std::any_of(players_.begin(),players_.end(),[](const auto& entry) {
        const auto& p=entry.second;
        return p.deployed && (p.inventory.held() || p.handInventory.active());
    });
    if (saveDeferred_) return false;
    try {
        for (auto& [id,p]:players_) if (p.deployed) storeOperator(id,p);
        checkpoint_.fingerprint=scene_.fingerprint;
        campaign_->capture(checkpoint_);
        checkpoint_.fallen=fallen_.capture();
        interiors_.captureFurniture(checkpoint_.furnishedBuildings,checkpoint_.furnishedApartments);
        checkpoint_.boxes.clear();
        for (std::size_t i=0;i<scene_.boxes->count();++i) {
            const auto pose=scene_.boxes->pose(i);
            const bool removed=!scene_.boxes->active(i) && scene_.boxes->dormantBuilding(i).empty();
            checkpoint_.boxes.push_back({std::uint32_t(i),pose.center,pose.halfExtents,pose.rotation,removed});
        }
        checkpoint_.ground=captureAllGround(*scene_.groundItems);
        checkpoint_.vehicles.clear();
        VehicleReplication{}.append(*scene_.vehicles,tick_,checkpoint_.vehicles);
        checkpoint_.doors.clear();
        for (auto id:scene_.doors->checkpointDoors()) {
            const auto restraint=scene_.doors->restraint(id);
            checkpoint_.doors.push_back({static_cast<std::uint32_t>(id),scene_.doors->angle(id),
                                         restraint.maxFlexMeters,restraint.broken});
        }
        checkpoint_.windows.clear();
        if (auto* windows=scene_.collision->windows())
            for (const auto& change:windows->changes()) checkpoint_.windows.push_back(windows->state(change.second));
        auto disk=checkpoint_;
        rebaseWeaponCooldowns(disk,scene_.initialWeapons,viewer::SimulationClock::instance().seconds(),0);
        if (advance || won_ || (!missionRunning_ && !held_)) {
            disk.positions.clear();
            disk.deployedCount=disk.issued=0;
            disk.collected=0;
        }
        campaignRun_=CampaignSaves(missionOptions_.campaignDirectory).checkpoint(*campaignRun_,
            encodeCheckpoint(disk),advance || won_ ? std::vector<std::uint8_t>{} : baseline_,advance,campaign_->lastItemId());
        if (savePending_) missionNotice_="Progress saved.";
        savePending_=campaignCompletionPending_=false;
        return true;
    } catch (const std::exception& e) {
        savePending_=true;
        campaignCompletionPending_=advance;
        missionNotice_=std::string("Cannot save campaign. Retry saving. ")+e.what();
        return false;
    }
}
void World::finishField(const std::string& reason,FieldEnd end) {
    for (auto& [id,p]:players_) if (p.deployed) withdraw(id);
    // Both paths retain the field. Only a pause retains return points and
    // seats, including those of operators who left before the last survivor.
    if (end==FieldEnd::Retry) checkpoint_.positions.clear();
    missionRunning_=false;
    recall_.reset();
    ++missionRevision_;
    missionNotice_=reason;
    held_=!won_;
    saveCampaign(campaignCompletionPending_);
    if (won_) {
        checkpoint_.positions.clear();
        checkpoint_.deployedCount=checkpoint_.issued=0;
        checkpoint_.collected=0;
        won_=false;
    }
}
void World::closeSession() {
    if (campaign_ && missionRunning_) finishField("Session closed.",FieldEnd::Pause);
    if (savePending_) throw std::runtime_error(missionNotice_);
}
void World::resetMission() {
    try {
        auto restored=restoreCheckpoint(baseline_);
        campaignRun_=CampaignSaves(missionOptions_.campaignDirectory).checkpoint(*campaignRun_,baseline_,{},false,campaign_->lastItemId());
        checkpoint_=std::move(restored);
        held_=liveWorld_=false;
        retryHint_.clear();
        for (auto& [id,p]:players_) {
            (void)id;
            p.missionReady=false;
            loadOperator(p);
        }
        ++missionRevision_;
        missionNotice_="Mission reset. Choose your operator and ready up.";
    } catch (const std::exception& e) { missionNotice_=std::string("Cannot reset mission. ")+e.what(); }
}
void World::updateRecall(Clock::time_point now) {
    if (recall_ && now>=*recall_) finishField("Team recalled. Progress saved.",FieldEnd::Victory);
}
} // namespace multiplayer
