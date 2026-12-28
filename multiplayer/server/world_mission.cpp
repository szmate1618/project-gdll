#include "world.hpp"
#include "window_layer.hpp"
#include "simulation_clock.hpp"
#include "zombie_navigation.hpp"
#include "zombie_scenario.hpp"
#include <algorithm>

namespace multiplayer {
MissionStatus World::missionStatus(std::uint32_t observer) const {
    MissionStatus result;
    result.revision=missionRevision_;
    result.coordinator=players_.empty()?0:players_.begin()->first;
    result.running=missionRunning_;
    result.briefing=!missionRunning_ || !players_.at(observer).deployed;
    result.title=missionOptions_.title; result.description=missionOptions_.description;
    result.notice=missionNotice_;
    for (const auto& [id,player]:players_) result.members.push_back({id,player.characterName,player.missionReady,player.deployed});
    if (campaign_) {
        result.campaign=true; result.completed=campaignRun_->completed;
        result.finished=campaignRun_->completed==campaignMissionCount;
        result.title=campaignConfig().title+" / "+campaignRun_->name+" / "+campaignMissionTitle(campaignRun_->completed);
        result.description=campaignMissionBriefing(campaignRun_->completed);
        if (missionRunning_) {
            const auto& player=players_.at(observer);
            campaign_->describe(result, player.controller.feet(), vehicleSeats_.car(observer)==noVehicle);
        } else {
            result.hint=retryHint_;
            result.objective="Progress: "+std::to_string(campaignRun_->completed)+" / "+
                std::to_string(campaignMissionCount)+" missions completed";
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
        player.body.follow(player.camera.position(),player.camera.direction(),false);
        player.vitals={}; player.combatFeedback={}; player.velocity={};
        player.inventoryDrag.cancel(); player.pendingInventoryActions.clear();
        player.weapons=scene_.initialWeapons; player.inventory=scene_.initialInventory;
        player.weaponSwitch={}; player.weaponReload={};
        player.kick = {};
        player.punchSequence = player.punchTick = 0;
        player.punchHistory = {};
        player.secondaryNeedsRelease = player.reloadRequested = false;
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
    scene_.dogs.behaviors.clear(); // Releases fetch joints before retiring corpses.
    scene_.dogs.instances=startingDogs_; scene_.dogs.rebuildSpatialIndex();
    scene_.grenades=std::make_unique<viewer::Grenades>(scene_.physics);
    scene_.doors->reset();
    if (auto* windows=scene_.collision->windows(); windows && !missionOptions_.persistentWindows) windows->reset();
    for (std::size_t box=0;box<scene_.boxes->count();++box) scene_.boxes->retire(box);
    if (campaign_) campaign_->prepare(campaignRun_->completed,players_.size());
    else if (missionStarted_ || missionOptions_.scaledScenario) prepareScenario();
    interiors_.resetFurniture();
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
        const auto feet=campaign_->spawn(slot);
        if (!player.controller.startFalling(feet+glm::vec3(0,player.controller.eyeHeight(),0),*scene_.collision))
            throw std::runtime_error("Campaign starting position became obstructed");
        player.camera.setPosition(player.controller.eyePosition());
    } else if (race_) race_->join(id,vehicleSeats_,player.controller,player.camera,viewer::SimulationClock::instance().seconds());
    else {
        auto eye=scene_.spawnEye; eye.x+=float((id-1)%maxPlayers);
        if (!player.controller.spawn(eye,*scene_.collision)) throw std::runtime_error("No safe mission spawn");
        player.camera.setPosition(player.controller.eyePosition());
    }
    player.camera.setOrientation(scene_.spawnOrientation.x,scene_.spawnOrientation.y);
    player.deployed=true; player.missionReady=true;
    player.held={}; player.held.movement.yawDegrees=player.camera.yawDegrees();
    player.held.slot = static_cast<std::uint8_t>(player.weapons.slot());
    player.held.preserveEquippedSlot = true;
    player.held.pitch=player.camera.pitchDegrees();
    sleepPlan_.join(id,viewer::SimulationClock::instance().seconds());
}
void World::missionControl(std::uint32_t id,const MissionControl& control) {
    if (!missionOptions_.enabled || control.revision!=missionRevision_ || !players_.count(id)) return;
    auto& player=players_.at(id);
    if (control.action==MissionAction::Abandon) {
        if (missionRunning_ && player.deployed) returnToBriefing(player.characterName+" abandoned the mission. Ready up to retry.");
        return;
    }
    if (campaignRun_ && campaignRun_->completed==campaignMissionCount) return;
    if (control.action==MissionAction::Ready) {
        if (!player.deployed) {
            player.missionReady=control.ready;
            if (missionRunning_ && control.ready) {
                try { deployPlayer(id,player); ++missionRevision_; }
                catch (const std::exception& e) {
                    player.campaignSlot.reset();
                    player.missionReady=false;
                    missionNotice_=e.what();
                }
            }
        }
        return;
    }
    if (control.action!=MissionAction::Start) {
        if (campaign_ && missionRunning_ && player.deployed && player.vitals.health()>0 &&
            !player.weaponSwitch.pending() && !player.weaponReload.pending() &&
            !player.inventoryDrag.held() && !player.handInventory.active())
            campaign_->interact(control.action,player.controller.feet(),vehicleSeats_.car(id)==noVehicle,
                                player.inventory,player.weapons);
        return;
    }
    if (missionRunning_ || id!=players_.begin()->first ||
        std::any_of(players_.begin(),players_.end(),[](const auto& p) { return !p.second.missionReady; })) return;
    try {
        if (campaignCompletionPending_) {
            campaignRun_=CampaignSaves(missionOptions_.campaignDirectory).complete(campaignRun_->id,campaignRun_->completed);
            campaignCompletionPending_=false;
            returnToBriefing("Mission completion saved. Ready up for the next mission.");
            const auto& debriefing=campaignConfig().missions.at(campaignRun_->completed-1).debriefing;
            if (!debriefing.empty()) missionNotice_+=" "+debriefing;
            return;
        }
        prepareMission();
        for (auto& [memberId,member]:players_) deployPlayer(memberId,member);
        missionRunning_=true; missionNotice_.clear(); retryHint_.clear(); ++missionRevision_;
    } catch (const std::exception& error) {
        returnToBriefing(std::string("Cannot start mission: ")+error.what());
    }
}
void World::updateMission() {
    std::vector<CampaignParticipant> participants;
    bool allAlive=true;
    for (const auto& [id,player]:players_) if (player.deployed) {
        allAlive &= player.vitals.health()>0;
        participants.push_back({player.controller.feet(),player.vitals.health()>0,&player.inventory,&player.weapons});
    }
    if (participants.empty()) { returnToBriefing("The mission team left. Ready up to start again."); return; }
    if (campaign_ && !allAlive) {
        retryHint_=campaignConfig().missions.at(campaignRun_->completed).failureDebriefing;
        returnToBriefing("A survivor was lost. Mission failed; campaign progress is unchanged.");
        return;
    }
    if (campaign_ && campaign_->update(participants)) {
        try {
            // Persist before advertising the next briefing.
            campaignRun_=CampaignSaves(missionOptions_.campaignDirectory).complete(campaignRun_->id,campaignRun_->completed);
            returnToBriefing(campaignRun_->completed==campaignMissionCount ? "Máriabesnyő campaign complete. Progress saved." : "Mission complete. Progress saved. Prepare for the next mission.");
            const auto& debriefing=campaignConfig().missions.at(campaignRun_->completed-1).debriefing;
            if (!debriefing.empty()) missionNotice_+=" "+debriefing;
        } catch (const std::exception& error) {
            campaignCompletionPending_=true;
            returnToBriefing(std::string("Mission complete; cannot save progress. Ready/start to retry saving: ")+error.what());
        }
    }
}
} // namespace multiplayer
