#include "world.hpp"
#include "inventory/pickup_placement.hpp"
#include "window_layer.hpp"
#include "simulation_clock.hpp"
#include "zombie_navigation.hpp"
#include "zombie_scenario.hpp"
#include <algorithm>
#include <utility>

namespace multiplayer {
MissionStatus World::missionStatus(std::uint32_t observer) const {
    MissionStatus result;
    result.revision=missionRevision_;
    result.coordinator=players_.empty()?0:players_.begin()->first;
    result.running=missionRunning_;
    result.briefing=!missionRunning_ || !players_.at(observer).deployed;
    result.title=missionOptions_.title; result.description=missionOptions_.description;
    result.notice=missionNotice_;
    const auto& viewer=players_.at(observer);
    if (viewer.pendingDeployment) result.notice="Receiving operator appearance...";
    result.owner=owner_;
    result.operatorId=viewer.operatorId;
    result.operatorRevision=viewer.operatorRevision;
    result.race=race_!=nullptr;
    for (const auto& [id,player]:players_)
        result.members.push_back({id,player.characterName,player.missionReady,player.deployed,campaign_ && player.vitals.health()<=0});
    if (campaign_) {
        result.campaign=true;
        result.onHold=held_ && !missionRunning_;
        result.paused=result.onHold && !checkpoint_.positions.empty();
        result.savePending=savePending_;
        result.victory=won_;
        result.choosingVictory=viewer.choosingVictory;
        result.rejoining=!viewer.deployed && checkpoint_.positions.count(viewer.key());
        result.canReturn=won_ && result.rejoining && !recall_ && viewer.vitals.health()>0;
        if (recall_) result.recallSeconds=std::max(1,int(std::ceil(std::chrono::duration<double>(*recall_-Clock::now()).count())));
        const auto field=campaignRun_->completed-(won_ ? 1u : 0u);
        result.completed=viewer.deployed ? field : campaignRun_->completed;
        result.finished=result.completed==campaignMissionCount;
        if (field<campaignMissionCount) result.missionName=campaignConfig().missions[field].title;
        result.title=campaignConfig().title+" / "+campaignRun_->name+" / "+campaignMissionTitle(result.completed);
        result.description=campaignMissionBriefing(result.completed);
        if (!viewer.deployed) {
            const auto prefix=viewer.libraryId+":";
            for (const auto& [key,record]:checkpoint_.operators) if (key.compare(0,prefix.size(),prefix)==0)
                result.operators.push_back({key.substr(prefix.size()),float(record.health.health()/
                    record.health.attributes().baseStats().health),!record.health.injuries().empty()});
        }
        if (missionRunning_ && (!won_ || viewer.deployed)) {
            campaign_->describe(result,viewer.controller.feet(),vehicleSeats_.car(observer)==noVehicle);
            if (won_) result.objective="Mission complete";
        } else {
            result.objective="Progress: "+std::to_string(campaignRun_->completed)+" / "+
                std::to_string(campaignMissionCount)+" missions completed";
        }
        if (result.onHold) {
            result.hint=retryHint_;
            if (liveWorld_) {
                MissionStatus held;
                campaign_->describe(held,viewer.controller.feet(),true);
                result.progress=held.objective;
            } else result.progress=result.paused ? "Saved field positions, equipment and injuries" :
                "Saved world, equipment and injuries";
        }
        result.extraction=campaign_->extraction(); result.target=campaign_->target();
        result.buildings=campaign_->buildings();
    }
    return result;
}
void World::returnToBriefing(const std::string& notice) {
    missionRunning_=false; missionNotice_=notice; ++missionRevision_;
    for (auto& [id,player]:players_) {
        player.handInventory.release(player.interaction,*scene_.groundItems,player.weapons);
        player.interaction.cancel();
        player.context = {};
        player.fall.reset();
        player.body.follow(player.camera.position(),player.camera.direction(),false);
        vehicleSeats_.leave(id);
        sleepPlan_.leave(id,viewer::SimulationClock::instance().seconds());
        player.deployed=player.missionReady=false; player.campaignSlot.reset();
        player.weapons.cancelTrigger();
    }
}
void World::prepareMission() {
    // Release every borrower before erasing ground bodies or retiring actors.
    for (auto& [id,player]:players_) {
        player.handInventory.release(player.interaction,*scene_.groundItems,player.weapons);
        player.interaction.cancel(); vehicleSeats_.leave(id);
        player.context = {};
        if (race_) race_->leave(id);
        player.fall.reset();
        player.body.follow(player.camera.position(),player.camera.direction(),false);
        player.combatFeedback={}; player.velocity={};
        player.inventoryDrag.cancel(); player.pendingInventoryActions.clear();
        if (!campaign_) {
            player.vitals={};
            player.weapons=scene_.initialWeapons; player.inventory=scene_.initialInventory;
        }
        player.weaponSwitch={}; player.weaponReload={};
        player.kick = {};
        player.punchSequence = player.punchTick = 0;
        player.punchHistory = {};
        player.secondaryNeedsRelease = player.reloadRequested = false;
        player.spray={};
        player.swordCombat={}; player.axeCombat={}; player.craftedCombat={};
        player.controller=viewer::FPSController{};
        player.controller.setDayLengthSeconds(scene_.dayNight.dayLengthSeconds);
        player.started=false; player.triggerNeedsRelease=true;
        if (!player.pending.empty()) player.resolved=player.pending.rbegin()->first;
        player.pending.clear(); player.held={};
        // Use the new spawn camera until this attempt reports its own view.
        player.replicationView.reset();
        player.replication.resetMission();
        player.signals.clear(); player.campaignSlot.reset();
    }
    sleepPlan_=viewer::SleepPlan{};
    const bool retry=campaign_ && held_;
    const bool rebuild=campaign_ && !retry && campaignConfig().missions.at(campaignRun_->completed).rebuildWorld;
    const bool keep=campaign_ && liveWorld_ && !rebuild;
    if (!keep) {
        scene_.paint.clear();
        bulletHistory_={};
        fallen_.clear();
        scene_.dogs.behaviors.clear();
        scene_.dogs.instances=startingDogs_; scene_.dogs.rebuildSpatialIndex();
        scene_.grenades=std::make_unique<viewer::Grenades>(scene_.physics);
        scene_.doors->reset();
        if (auto* windows=scene_.collision->windows(); windows && (campaign_ || !missionOptions_.persistentWindows)) windows->reset();
        if (campaign_) {
            while (scene_.boxes->count()) scene_.boxes->remove(scene_.boxes->count()-1);
        } else for (std::size_t box=0;box<scene_.boxes->count();++box) scene_.boxes->retire(box);
        interiors_.resetFurniture();
    }
    if (campaign_) {
        if (!retry) baseline_=campaignRun_->checkpoint;
        if (!(retry && keep)) {
            const bool inherit=!rebuild && !checkpoint_.fingerprint.empty();
            campaign_->prepare(campaignRun_->completed,retry ? checkpoint_.deployedCount : players_.size(),
                               inherit ? &checkpoint_ : nullptr,keep);
            if (inherit && !keep) restoreEnvironment();
            interiors_.setHouseClearance(campaign_->spawnClearance());
        }
        liveWorld_=true;
        held_=false;
    } else if (missionStarted_ || missionOptions_.scaledScenario) prepareScenario();
    mapMarks_.clear();
    if (campaign_) {
        mapMarks_.push_back({nextMapMark_++,0,campaign_->extraction()});
        if (campaignRun_->completed) mapMarks_.push_back({nextMapMark_++,0,campaign_->target()});
    }
    missionStarted_=true;
    ++missionAttempt_;
}
void World::prepareScenario() {
    auto& zombies=scene_.zombies;
    for (std::size_t id=0;id<zombies.instances.size();++id) {
        zombies.removeRagdoll(id);
        zombies.setInteriorSleeping(id,true);
    }
    if (missionStarted_) {
        if (scene_.interiorZombies) {
            const auto reserve=scene_.interiorZombies->reserveCount();
            scene_.interiorZombies=std::make_unique<viewer::InteriorZombies>(zombies.instances.size()-reserve,reserve);
        }
        for (const auto& pose:scene_.groundItems->poses()) scene_.groundItems->erase(pose.entry.id);
        for (const auto& pose:startingItems_)
            scene_.groundItems->add(pose.entry.item,pose.entry.quantity,pose.entry.weapon,pose.body.center,{},pose.body.rotation);
        for (std::size_t car=0;car<startingVehicles_.size();++car)
            scene_.vehicles->resetParked(car,startingVehicles_[car]);
    }
    if (const auto& scenario=missionOptions_.scaledScenario) {
        const auto* mesh=zombies.navigation() ? &zombies.navigation()->mesh() : nullptr;
        const auto actors=viewer::generateZombieScenario(*scene_.collision,scene_.model,mesh,*scenario,players_.size());
        viewer::deployZombieScenario(zombies,actors);
    } else {
        for (std::size_t id=0;id<startingZombies_.size();++id)
            if (!startingZombies_[id].second) zombies.respawnZombie(id,startingZombies_[id].first);
        zombies.rebuildSpatialIndex();
        zombies.restartScenarioRoutes();
        if (arena_) arena_=std::make_unique<ArenaSession>(scene_);
    }
}
void World::deployPlayer(std::uint32_t id, ServerPlayer& player) {
    if (campaign_) {
        std::size_t slot=0;
        for (;;++slot) {
            if (slot==maxPlayers) throw std::runtime_error("Campaign starting positions are full");
            if (std::none_of(players_.begin(),players_.end(),[&](const auto& p) { return p.second.campaignSlot==slot; })) break;
        }
        player.campaignSlot=slot;
        // The initial roster commits as a batch. For a late arrival, persist
        // the new IDs before adding anything to the already live world.
        const auto key=player.key();
        const auto spawn=campaign_->spawn(slot,!checkpoint_.operators.count(key),[&] {
            if (missionRunning_)
                CampaignSaves(missionOptions_.campaignDirectory).recordItems(*campaignRun_,campaign_->lastItemId());
        });
        const auto saved=checkpoint_.positions.find(key);
        const auto startEye=spawn.feet+glm::vec3(0,player.controller.config().eyeHeight,0);
        bool restored=false;
        if (saved!=checkpoint_.positions.end()) {
            const auto& position=saved->second;
            restored=(position.vehicle!=noVehicle && vehicleSeats_.tryAssign(id,position.vehicle,position.seat,
                position.driving,player.controller,player.camera)) || campaign_->restorePosition(player.controller,position.feet);
        }
        if (!restored && !player.controller.startFalling(startEye,*scene_.collision) &&
            !player.controller.spawn(startEye,*scene_.collision))
            throw std::runtime_error("Campaign starting position became obstructed");
        if (spawn.equipped) {
            const auto& item=*spawn.equipped;
            const auto storage=viewer::pickupPlacement(player.inventory,item,0);
            if (!storage || !player.inventory.insert(item,0,*storage) || !player.weapons.equipCrafted(item))
                throw std::runtime_error("Cannot equip campaign starting item: "+item.prototype());
            player.inventory.assignPickupShortcut(item);
        }
        player.camera.setPosition(player.controller.eyePosition());
    } else if (race_) race_->join(id,vehicleSeats_,player.controller,player.camera,viewer::SimulationClock::instance().seconds());
    else {
        auto eye=scene_.spawnEye; eye.x+=float((id-1)%maxPlayers);
        if (!player.controller.spawn(eye,*scene_.collision)) throw std::runtime_error("No safe mission spawn");
        player.camera.setPosition(player.controller.eyePosition());
    }
    if (!campaign_ || vehicleSeats_.car(id)==noVehicle)
        player.camera.setOrientation(scene_.spawnOrientation.x,scene_.spawnOrientation.y);
    player.deployed=true; player.missionReady=true;
    player.held={}; player.held.movement.yawDegrees=player.camera.yawDegrees();
    player.held.slot = static_cast<std::uint8_t>(player.weapons.slot());
    player.held.preserveEquippedSlot = true;
    player.held.pitch=player.camera.pitchDegrees();
    sleepPlan_.join(id,viewer::SimulationClock::instance().seconds());
}
void World::setAppearance(std::uint32_t id, AppearanceBytes appearance) {
    auto& player=players_.at(id);
    player.appearance=std::move(appearance);
    if (const auto pending=std::exchange(player.pendingDeployment,{})) missionControl(id,*pending);
}
void World::missionControl(std::uint32_t id,const MissionControl& control) {
    if (!missionOptions_.enabled || savedAndExiting_ || control.revision!=missionRevision_ || !players_.count(id)) return;
    auto& player=players_.at(id);
    const auto action=control.action;
    if (action==MissionAction::SaveAndExit) {
        if (!campaign_ || id!=owner_ || (savePending_ && !missionRunning_)) return;
        if (missionRunning_) finishField("Campaign saved.",FieldEnd::Pause);
        savedAndExiting_=!savePending_ && !saveDeferred_;
        return;
    }
    if (action==MissionAction::ChooseOperator && !player.deployed && !control.operatorId.empty() && !control.name.empty()) {
        const auto key=player.libraryId+":"+control.operatorId;
        if (campaign_) {
            const auto stored=checkpoint_.operators.find(key);
            if (stored!=checkpoint_.operators.end() && stored->second.health.health()<=0) return;
            for (const auto& [otherId,other]:players_) if (id!=otherId && other.key()==key) return;
        }
        player.operatorId=control.operatorId;
        player.characterName=control.name;
        player.appearance.reset();
        player.pendingDeployment.reset();
        if (campaign_) loadOperator(player);
        ++player.operatorRevision;
        player.missionReady=false;
        if (control.ready && (!missionRunning_ || won_))
            missionControl(id,{MissionAction::Ready,control.revision,true});
        return;
    }
    // The control lane can overtake a large painting on the bulk lane.
    // Don't deploy this operator until we can preserve their actual look.
    if (!player.deployed && player.expectsAppearance && !player.appearance &&
        (action==MissionAction::Ready || action==MissionAction::ReturnToField)) {
        if (action==MissionAction::Ready && !control.ready) player.pendingDeployment.reset();
        else player.pendingDeployment=control;
        return;
    }
    if (action==MissionAction::Abandon) {
        if (!campaign_ && missionRunning_ && player.deployed)
            returnToBriefing(player.characterName+" abandoned the mission. Ready up to retry.");
        return;
    }
    const auto rejoin=[&] {
        try { deployPlayer(id,player); }
        catch (const std::exception& e) {
            player.campaignSlot.reset();
            player.missionReady=false;
            missionNotice_=e.what();
        }
    };
    if (campaign_) {
        if (action==MissionAction::RetrySave && savePending_ && !missionRunning_) {
            const bool advance=campaignCompletionPending_;
            if (saveCampaign(advance)) {
                if (advance) { held_=false; checkpoint_.positions.clear(); }
                missionNotice_="Progress saved."; ++missionRevision_;
            }
            return;
        }
        if (!player.deployed && id==owner_) {
            if (action==MissionAction::Reset && held_ && !missionRunning_ && !savePending_) resetMission();
            if (won_ && action==MissionAction::Recall && !recall_) recall_=Clock::now()+std::chrono::seconds(60);
            if (action==MissionAction::CancelRecall) recall_.reset();
        }
        if (player.deployed && (action==MissionAction::Retreat || (won_ && action==MissionAction::AcceptVictory))) {
            withdraw(id);
            if (std::none_of(players_.begin(),players_.end(),[](const auto& p){return p.second.deployed;}))
                finishField(won_ ? "Victory saved. Everyone is back." : "Mission on hold. Retry when ready.",
                            won_ ? FieldEnd::Victory : FieldEnd::Retry);
            else saveCampaign();
            return;
        }
        if (won_ && player.choosingVictory && action==MissionAction::KeepPlaying) {
            player.choosingVictory=false;
            sleepPlan_.join(id,viewer::SimulationClock::instance().seconds());
        }
        if (won_ && action==MissionAction::ReturnToField && !player.deployed && !recall_ &&
            checkpoint_.positions.count(player.key()) && player.vitals.health()>0) {
            rejoin();
            return;
        }
        if (campaignRun_->completed==campaignMissionCount || savePending_) return;
    }
    if (action==MissionAction::Ready) {
        if (!player.deployed && (!campaign_ || player.vitals.health()>0)) {
            player.missionReady=control.ready;
            if (missionRunning_ && !won_ && control.ready) rejoin();
        }
        return;
    }
    if (action!=MissionAction::Start || missionRunning_ || id!=players_.begin()->first ||
        std::any_of(players_.begin(),players_.end(),[](const auto& p) { return !p.second.missionReady; })) return;
    try {
        prepareMission();
        for (auto& [memberId,member]:players_) deployPlayer(memberId,member);
        if (campaign_)
            CampaignSaves(missionOptions_.campaignDirectory).recordItems(*campaignRun_,campaign_->lastItemId());
        missionRunning_=true; missionNotice_.clear(); retryHint_.clear(); ++missionRevision_;
#if GD_CAMPAIGN_TRACE
        if (campaign_ && !trace_) trace_ = CampaignTrace::open(scene_, players_);
#endif
    } catch (const std::exception& error) {
        if (campaign_) { liveWorld_=false; held_=checkpoint_.deployedCount!=0; }
        returnToBriefing(std::string("Cannot start mission: ")+error.what());
        if (campaign_) for (auto& [memberId,member]:players_) loadOperator(member);
    }
}
void World::updateMission() {
    std::vector<CampaignParticipant> participants;
    bool loss=false;
    for (auto& [id,player]:players_) if (player.deployed) {
        if (campaign_ && player.vitals.health()<=0) {
            loss=true;
            withdraw(id);
            continue;
        }
        // Retain the stride and foot plants for a death mid-step. Only solve
        // the skin and upper-body contacts once, at the actual handoff.
        if (campaign_ && !player.fall.active() && vehicleSeats_.car(id)==noVehicle) {
            if (!player.campaignGait) player.campaignGait=std::make_unique<viewer::PlayerLocomotion>(playerGaits_);
            player.campaignGait->update(tickSeconds,player.controller.movementState(),
                                        {*scene_.collision,&scene_.floorplans->stairs()});
        } else player.campaignGait.reset();
        participants.push_back({player.controller.feet(),player.vitals.health()>0,&player.inventory,&player.weapons});
    }
    if (!campaign_) {
        if (participants.empty()) returnToBriefing("The mission team left. Ready up to start again.");
        return;
    }
    if (loss && !won_) {
        retryHint_=campaignConfig().missions.at(campaignRun_->completed).failureDebriefing;
        finishField("Operator lost. Choose a replacement to retry.",FieldEnd::Retry);
        return;
    }
    if (participants.empty()) { finishField("Everyone returned to briefing.",FieldEnd::Retry); return; }
    if (saveDeferred_ || loss) saveCampaign();
    if (won_) {
        return;
    }
    if (!campaign_->update(participants)) return;
    for (auto& [id,p]:players_) if (p.deployed) {
        p.handInventory.release(p.interaction,*scene_.groundItems,p.weapons);
        p.inventoryDrag.cancel();
        p.pendingInventoryActions.clear();
        p.weapons.cancelTrigger();
        p.choosingVictory=true;
        sleepPlan_.leave(id,viewer::SimulationClock::instance().seconds());
    }
    if (saveCampaign(true)) {
        won_=true;
        ++missionRevision_;
        missionNotice_="Victory saved.";
    } else {
        for (auto& [id,p]:players_) if (p.deployed) withdraw(id);
        missionRunning_=false;
        ++missionRevision_;
    }
}
} // namespace multiplayer
