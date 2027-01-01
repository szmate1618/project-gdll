#include "client/remote_weapon_playback.hpp"
#include "weapons.hpp"
#include "crafted_swing.hpp"
#include "melee_thrust.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace multiplayer;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
SoundEvent shot(std::uint64_t id, std::uint32_t player, std::uint8_t slot, std::uint64_t tick = 600) {
    return {id, tick, SoundKind::shot, player, slot, {12, 3, -7}};
}

void eyeMount() {
    RemoteWeaponPlayback playback;
    PlayerState player; player.id = 2; player.slot = 1;
    player.movement.feet = {10, 2, -4}; player.yaw = 0; player.pitch = 30;
    player.firearm = {1, {.003f, -.002f}};
    const auto raised = playback.sample(player, 9);
    require(raised && raised->motion.firearm.slope == player.firearm.slope, "Remote aim must work before the first shot");
    const glm::vec4 muzzle(-.0113252f,.0081202f,-.325f,1);
    require(glm::distance(raised->motion.localTransform*muzzle,muzzle) < .001f &&
            (raised->motion.localTransform*glm::vec4(0,0,.325f,1)).x > .09f,
            "The aimed SMG must clear the cheek while keeping the muzzle in place");
    playback.receiveShots({shot(1,2,1)}, {player}, 10);
    const auto fired = playback.sample(player, 10);
    require(fired && fired->motion.firearm.raise == 1 && fired->motion.angles.x > 0 && fired->motion.angles.x < 1,
        "Remote recoil did not use the braced grip");
    struct MountCase { viewer::PlayerStance stance; float posture, eyeHeight; };
    for (const auto sample : {MountCase{viewer::PlayerStance::Standing, 0.f, 1.7f},
                              MountCase{viewer::PlayerStance::Crouched, .5f, 1.35f},
                              MountCase{viewer::PlayerStance::Crouched, 1.f, 1.f},
                              MountCase{viewer::PlayerStance::Prone, 1.5f, .675f},
                              MountCase{viewer::PlayerStance::Prone, 2.f, .35f}}) {
        player.movement.stance = sample.stance;
        player.movement.posture = sample.posture;
        const auto pose = playback.sample(player, 0);
        require(bool(pose), "On-foot firearm has no remote weapon mount");
        const auto eye = player.movement.feet + glm::vec3(0, sample.eyeHeight, 0);
        require(glm::distance(glm::vec3(pose->eyeToWorld[3]), eye) < .00001f,
            "Remote gun mount did not follow the current eye throughout a stance transition");
        const auto forwardPoint = glm::vec3(pose->eyeToWorld * glm::vec4(0, 0, -2, 1));
        require(glm::distance(forwardPoint, eye + glm::vec3(std::sqrt(3.f), 1, 0)) < .00001f,
            "Remote gun mount did not preserve the player's yaw/pitch and local forward axis");
        require(glm::distance(glm::vec3(pose->eyeToWorld[0]), {0, 0, 1}) < .00001f &&
                std::abs(glm::determinant(glm::mat3(pose->eyeToWorld)) - 1) < .00001f,
            "Remote gun mount reflected or scaled the shared local geometry");
    }
    player.slot = static_cast<std::uint8_t>(viewer::swordSlot);
    player.sword = {{-1, 0}, 0}; player.swordSampleSeconds = 10;
    const auto swordWindup = playback.sample(player, 10), swordCut = playback.sample(player, 10.22);
    require(swordWindup && swordCut && swordWindup->motion.localTransform != swordCut->motion.localTransform,
        "Remote sword must continue its directional animation between snapshots");
    player.slot = static_cast<std::uint8_t>(viewer::axeSlot);
    player.sword = {{-1, 0}, .20f, .18f};
    const auto axeHit = playback.sample(player, 10), axeHeld = playback.sample(player, 10.1), axeRecover = playback.sample(player, 10.3);
    require(axeHit && axeHeld && axeRecover && axeHit->motion.localTransform == axeHeld->motion.localTransform &&
            axeRecover->motion.localTransform != axeHeld->motion.localTransform,
            "Remote axe must hold its authoritative contact angle until recovery");
    player.slot=static_cast<std::uint8_t>(viewer::craftedSlot);
    const auto craftedHit=playback.sample(player,10),craftedHeld=playback.sample(player,10.1),craftedRecover=playback.sample(player,10.3);
    require(craftedHit && craftedHeld && craftedRecover &&
            craftedHit->motion.localTransform==axeHit->motion.localTransform &&
            craftedHit->motion.localTransform==craftedHeld->motion.localTransform &&
            craftedRecover->motion.localTransform!=craftedHeld->motion.localTransform,
            "Remote custom tools must share the authoritative directional contact and recovery motion");
    player.vehicle = 0;
    for (const auto seat : {0, 1}) {
        player.seat = seat;
        for (std::uint8_t slot = 0; slot < 4; ++slot) {
            player.slot = slot;
            const auto pose = playback.sample(player, 0);
            require(pose && pose->slot == slot, "Drivers and passengers must retain their equipped firearm mount");
        }
        for (std::size_t slot = 4; slot < viewer::equipmentSlotCount; ++slot) {
            player.slot = static_cast<std::uint8_t>(slot);
            require(!playback.sample(player, 0), "Seated players must not display non-firearm equipment");
        }
    }
    player.seat = noVehicleSeat;
    player.vehicle = noVehicle; player.slot = 4;
    require(!playback.sample(player, 0), "Grenade was drawn as a remote firearm");
    player.slot = static_cast<std::uint8_t>(viewer::punchSlot);
    require(!playback.sample(player, 0), "Melee was drawn as a remote firearm");
    player.slot = 0; player.weaponSwitchRemaining = .5f;
    require(!playback.sample(player, 0), "Switching player retained an equipped weapon mesh");
    player.weaponSwitchRemaining = 0; player.reloadRemaining = 1;
    require(bool(playback.sample(player, 0)), "Reloading hid the equipped firearm");
}

void craftedSwingSpeed() {
    viewer::ItemInventoryConfig inventory;
    inventory.name="Heavy crafted tool"; inventory.type="equipment"; inventory.width=inventory.height=1;
    viewer::ItemModelConfig model; model.massKg=30;
    viewer::ItemModelPart part; part.name="head"; part.material="wood";
    part.center={0,1,0}; part.size={.2f,.4f,.2f}; model.parts.push_back(part);
    const auto item=viewer::Item("heavy_tool",inventory,{}, {"wood"}).withCrafting(model,{{}}).withId(1);
    const float rate=viewer::craftedSwingProperties(item).playbackRate;
    require(rate<.5f,"The remote speed fixture must describe a slow heavy tool");
    PlayerState player; player.id=2; player.slot=static_cast<std::uint8_t>(viewer::craftedSlot);
    player.equippedItem=item.id(); player.visibleCrafted=viewer::captureCraftedItem(item);
    player.sword={{-1,0},0}; player.swordSampleSeconds=10;
    player.sword.playbackRate=rate;
    RemoteWeaponPlayback playback;
    const auto slow=playback.sample(player,10.6);
    require(slow && slow->motion.localTransform!=glm::mat4(1),
            "A heavy remote tool must continue its swing beyond the ordinary recovery duration");
    const auto finished=playback.sample(player,10+(viewer::swordDurationSeconds+.01f)/rate);
    require(finished && finished->motion.localTransform==glm::mat4(1),
            "A heavy remote tool must recover at its physical swing rate");

    viewer::SwordMelee local; local.setPlaybackRate(rate);
    local.trigger(true); local.drag({-40,0}); require(local.update(10),"Local comparison swing did not start");
    const double sampleSeconds=10+.2/rate;
    const auto remote=playback.sample(player,sampleSeconds);
    const auto expected=viewer::swordMotion(local.pose(sampleSeconds)).localTransform;
    for (int column=0;column<4;++column)
        require(remote && glm::length(remote->motion.localTransform[column]-expected[column])<1e-5f,
                "Remote crafted playback must advance at the same speed as the local swing");
}

void thrustPlayback() {
    RemoteWeaponPlayback playback;
    for (const std::size_t slot : {viewer::swordSlot, viewer::axeSlot, viewer::craftedSlot}) {
        PlayerState player; player.id=2; player.slot=static_cast<std::uint8_t>(slot);
        viewer::SwordMelee local;
        const float rate=viewer::meleeThrustPlaybackRate(12.f,.5f);
        local.setThrustPlaybackRate(rate); local.thrust(true);
        require(local.update(10),"Local thrust fixture did not start");
        player.sword=local.pose(10); player.swordSampleSeconds=10;
        require(player.sword.attack==viewer::MeleeAttack::Thrust,"Thrust fixture published a swing");
        // Published rate remains authoritative even if strength changes after release.
        player.attributes.setUpperBodyMuscleMass(2.f);
        for (const float elapsed : {.04f,.2f,.46f,.64f,.7f}) {
            const double seconds=10+elapsed/rate;
            const auto remote=playback.sample(player,seconds);
            const auto expected=viewer::swordMotion(local.pose(seconds),viewer::meleeGuard(slot)).localTransform;
            for (int column=0;column<4;++column)
                require(remote && glm::length(remote->motion.localTransform[column]-expected[column])<1e-5f,
                        "Remote thrust must preserve attack kind and latched speed through recovery");
        }
        local.stopAt(.18f); player.sword=local.pose(10+.2/rate); player.swordSampleSeconds=10+.2/rate;
        const auto stopped=playback.sample(player,10+.3/rate);
        const auto expected=viewer::swordMotion(local.pose(10+.3/rate)).localTransform;
        for (int column=0;column<4;++column)
            require(stopped && glm::length(stopped->motion.localTransform[column]-expected[column])<1e-5f,
                    "A remote thrust must preserve its authoritative contact stop");
    }
}

void tickTimedFeedback() {
    RemoteWeaponPlayback playback;
    PlayerState player; player.id = 2; player.slot = 1; player.loaded = 30;
    const auto event = shot(1, player.id, player.slot);
    playback.receiveShots({event}, {player}, 10);
    const auto first = playback.sample(player, 10);
    require(first && first->motion.offset.z > .01f && first->flash.color.r > 0,
        "Remote shot event did not start recoil and muzzle light");
    const auto lights = playback.muzzleLights(10);
    require(lights.size() == 1 && lights[0].position == event.position && first->flash.position == event.position,
        "Remote muzzle light lost the authoritative event's world position");
    const auto decayed = playback.sample(player, 10.04);
    playback.receiveShots({event}, {player}, 10.04);
    const auto duplicate = playback.sample(player, 10.04);
    require(decayed && duplicate && decayed->motion.offset == duplicate->motion.offset &&
            decayed->flash.color == duplicate->flash.color && duplicate->flash.color.r < first->flash.color.r,
        "Repeated snapshot event retriggered remote recoil or flash");
    const auto recovered = playback.sample(player, 11);
    require(recovered && recovered->motion.offset == glm::vec3(0) && playback.muzzleLights(11).empty(),
        "Remote firearm effects did not recover on server time");
    require(player.loaded == 30 && player.shots == 0, "Presentation playback changed authoritative weapon state");

    RemoteWeaponPlayback late;
    late.receiveShots({event}, {player}, 10.05);
    const auto aged = late.sample(player, 10.05);
    require(aged && aged->flash.color.r > 0 && aged->flash.color.r < first->flash.color.r * .2f,
        "Late shot restarted its flash at receipt time instead of event time");
    require(late.muzzleLights(10.1).empty(), "Expired shot flash restarted after a late receipt");
}

void sourceAndWeaponIdentity() {
    RemoteWeaponPlayback playback;
    PlayerState player; player.id = 2; player.slot = 1;
    auto reload = shot(1, player.id, 1); reload.kind = SoundKind::reload;
    playback.receiveShots({reload, shot(2, 99, 1), shot(3, player.id, 4)}, {player}, 10);
    require(playback.muzzleLights(10).empty(), "Reload, unknown player or grenade created a muzzle light");
    playback.receiveShots({shot(4, player.id, 0)}, {player}, 10);
    const auto otherSlot = playback.sample(player, 10);
    require(otherSlot && otherSlot->motion.offset == glm::vec3(0) && otherSlot->flash.color == glm::vec3(0),
        "Shot from a previous equipment slot animated a different gun");
    player.slot = 0;
    require(playback.sample(player, 10)->motion.offset.z > 0, "Shot feedback lost its own weapon identity");
    player.vehicle = 0;
    playback.receiveShots({}, {player}, 10);
    require(playback.muzzleLights(10).empty(), "Seated player retained an on-foot muzzle light");
}

void membershipAndFutureEvents() {
    RemoteWeaponPlayback playback;
    std::vector<PlayerState> players(maxPlayers);
    std::vector<SoundEvent> events;
    for (std::size_t i = 0; i < players.size(); ++i) {
        players[i].id = static_cast<std::uint32_t>(i + 2);
        events.push_back(shot(i + 1, players[i].id, 0));
    }
    playback.receiveShots(events, players, 10);
    require(playback.muzzleLights(10).size() == maxPlayers, "Eight remote actors lost distinct muzzle lights");
    playback.receiveShots({}, {players.front()}, 10);
    require(playback.muzzleLights(10).size() == 1, "Departed players retained presentation state");
    playback.receiveShots({}, {}, 10);
    require(playback.muzzleLights(10).empty(), "Disconnected population retained muzzle lights");
    require(playback.sample(players.front(), 10)->motion.offset == glm::vec3(0),
        "Rejoining actor inherited an old recoil pose");
    const auto future = shot(100, players.front().id, 0, 1200);
    playback.receiveShots({future}, {players.front()}, 10);
    require(playback.muzzleLights(10).empty(), "Future event bypassed buffered shot playback");
    playback.receiveShots({future}, {players.front()}, 20);
    require(playback.muzzleLights(20).size() == 1, "Scheduled future event did not play when its tick arrived");
}
} // namespace

int main() {
    try {
        eyeMount(); craftedSwingSpeed(); thrustPlayback(); tickTimedFeedback(); sourceAndWeaponIdentity(); membershipAndFutureEvents();
        std::cout << "Remote weapon mounts, shot clocks, lights and membership passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
