#include "world.hpp"
#include "inventory_state.hpp"
#include "player_pose.hpp"
#include "player_fall_pose.hpp"
#include "simulation_clock.hpp"
#include "window_layer.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>

namespace multiplayer {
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
    std::map<std::string,viewer::WeaponItem> magazines;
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
    const auto state=playerPoseState(id,p);
    OperatorBody body;
    body.appearance=p.appearance;
    if (state.physical) body.parts=state.physical->parts;
    else if (const auto fixed=physicalOrSeatedPose(state,scene_.vehicles.get(),seatFits_))
        body.parts=viewer::physicalParts(*fixed);
    else {
        const viewer::PlayerGround ground(*scene_.collision,&scene_.floorplans->stairs());
        const PlayerPoseSources sources{scene_.vehicles.get(),scene_.boxes.get(),scene_.groundItems.get()};
        if (!p.campaignGait) p.campaignGait=std::make_unique<viewer::PlayerLocomotion>(playerGaits_);
        p.campaignGait->update(tickSeconds,poseMovement(state,sources.vehicles),ground);
        viewer::PlayerUpperBody upper;
        body.parts=viewer::physicalParts(locomotionPalette(state,p.campaignGait->pose(),upper,ground,sources,0,true,{}));
    }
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
    p.campaignGait.reset();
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
    p.campaignSlot.reset();
    p.pending.clear(); p.held={}; p.started=false;
    if (p.vitals.health()<=0) dropOperator(id,p);
    p.fall.reset();
    storeOperator(id,p);
    vehicleSeats_.leave(id);
}

void World::restoreEnvironment() {
    fallen_.restore(scene_.physics,checkpoint_.fallen);
    interiors_.restoreFurniture(checkpoint_.furnishedBuildings,checkpoint_.furnishedApartments);
    for (const auto& box:checkpoint_.boxes) {
        if (box.id!=scene_.boxes->count()) throw std::runtime_error("Invalid saved box ID");
        scene_.boxes->add(box.center,box.halfExtents*2.f);
        scene_.boxes->setPose(box.id,box.center,box.rotation);
        if (box.removed) scene_.boxes->retire(box.id);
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
        scene_.vehicles->resetParked(s.id,pose,&scene_.groundItems->collisionBodies());
        scene_.vehicles->setRadioOn(s.id,s.radioOn);
        if (checkpoint_.inferLegacySeats) {
            // Older saves recorded the exact seated feet, but no ignition state.
            for (std::size_t seat=0;seat<scene_.vehicles->config(s.id).seats.size();++seat) {
                const auto feet=viewer::vehicleSeat(*scene_.vehicles,s.id,seat)-glm::vec3(0,viewer::FPSConfig{}.eyeHeight,0);
                for (auto& [key,position]:checkpoint_.positions) if (glm::distance(feet,position.feet)<.001f) {
                    position.vehicle=s.id;
                    position.seat=static_cast<std::uint8_t>(seat);
                }
            }
        }
    }
    checkpoint_.inferLegacySeats=false;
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
            checkpoint_.boxes.push_back({std::uint32_t(i),pose.center,pose.halfExtents,pose.rotation,!scene_.boxes->active(i)});
        }
        checkpoint_.ground=captureAllGround(*scene_.groundItems);
        checkpoint_.vehicles.clear();
        VehicleReplication{}.append(*scene_.vehicles,tick_,checkpoint_.vehicles);
        checkpoint_.doors.clear();
        for (auto id:scene_.doors->activeDoors()) {
            const auto restraint=scene_.doors->restraint(id);
            checkpoint_.doors.push_back({static_cast<std::uint32_t>(id),scene_.doors->angle(id),
                                         restraint.maxFlexMeters,restraint.broken});
        }
        checkpoint_.windows.clear();
        if (auto* windows=scene_.collision->windows())
            for (const auto& change:windows->changes()) checkpoint_.windows.push_back(windows->state(change.second));
        auto disk=checkpoint_;
        if (advance || won_ || (!missionRunning_ && !held_)) {
            disk.positions.clear();
            disk.deployedCount=disk.issued=disk.collected=0;
        }
        campaignRun_=CampaignSaves(missionOptions_.campaignDirectory).checkpoint(*campaignRun_,
            encodeCheckpoint(disk),advance || won_ ? std::string{} : baseline_,advance);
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
        checkpoint_.deployedCount=checkpoint_.issued=checkpoint_.collected=0;
        won_=false;
    }
}
void World::closeSession() {
    if (campaign_ && missionRunning_) finishField("Session closed.",FieldEnd::Pause);
    if (savePending_) throw std::runtime_error(missionNotice_);
}
void World::resetMission() {
    try {
        auto restored=decodeCheckpoint(baseline_);
        campaignRun_=CampaignSaves(missionOptions_.campaignDirectory).checkpoint(*campaignRun_,baseline_,{},false);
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
