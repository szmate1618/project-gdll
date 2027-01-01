#include "client/audio_playback.hpp"
#include "client/sound_cues.hpp"
#include "client/weapon_feedback.hpp"
#include "crop_cover.hpp"
#include "weather.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void seatedWeapons(const multiplayer::Scene& scene, multiplayer::ClientAudio& audio) {
    using viewer::AudioEffect;
    const AudioEffect shots[] = {AudioEffect::pistol, AudioEffect::smg, AudioEffect::shotgun, AudioEffect::sniper};
    const AudioEffect reloads[] = {AudioEffect::reload, AudioEffect::reloadRifle, AudioEffect::reloadShotgun, AudioEffect::reloadRifle};
    for (const std::uint8_t seat : {0,1}) for (std::uint8_t slot = 0; slot < 4; ++slot) {
        multiplayer::PlayerState state; state.id = 1; state.vehicle = 0; state.seat = seat;
        state.slot = slot; state.loaded = 1;
        multiplayer::WeaponFeedbackPrediction feedback; feedback.reconcile(state);
        multiplayer::Command command; command.slot = slot;
        const auto effects = audio.stats().effects;
        const auto advance = [&](double now) {
            ++command.sequence;
            const auto result = feedback.advance(command,now,scene.initialWeapons,scene.initialInventory);
            // Probe playback once per seat; other slots check clip selection
            // without filling the bounded pool with overlapping local sounds.
            if (slot == 0) audio.playWeapon(result.sounds);
            return result;
        };
        command.left = true;
        const auto shot = advance(0);
        require(shot.firearmSlot == slot && shot.sounds == std::vector<AudioEffect>{shots[slot]},
                "Seated gunfire must emit the correct local sound and visual feedback");
        state.resolved = command.sequence; state.loaded = 0; state.shots = 1;
        feedback.reconcile(state);
        require(advance(.001).sounds.empty(), "Seated shot confirmation replayed its sound");
        command.left = false; advance(4);
        command.left = true;
        require(advance(5).sounds == std::vector<AudioEffect>{AudioEffect::emptyClick},
                "An empty seated firearm must click");
        require(advance(6).sounds.empty(), "A held seated trigger repeated its empty click");
        command.left = false; advance(7);
        command.left = true;
        require(advance(8).sounds == std::vector<AudioEffect>{AudioEffect::emptyClick},
                "A new seated trigger press must allow another empty click");
        command.left = false; command.reload = true;
        require(advance(9).sounds == std::vector<AudioEffect>{reloads[slot]},
                "Seated reload must emit the correct local sound");
        require(advance(10).sounds.empty(), "Pending seated reload repeated its sound");
        if (slot == 0) require(audio.stats().effects == effects + 4,
                "Driver/passenger gunfire, empty clicks and reload did not reach audio playback");
    }
    for (const std::uint8_t slot : {4,5,6}) {
        multiplayer::PlayerState state; state.id = 1; state.vehicle = 0; state.seat = 1;
        state.slot = slot; state.loaded = 1;
        multiplayer::WeaponFeedbackPrediction feedback; feedback.reconcile(state);
        multiplayer::Command command; command.sequence = 1; command.slot = slot; command.left = command.reload = true;
        const auto result = feedback.advance(command,0,scene.initialWeapons,scene.initialInventory);
        require(result.sounds.empty() && !result.firearmSlot, "Unsupported seated items emitted weapon feedback");
    }
}
}
int main(int argc, char** argv) {
    try {
        require(argc == 3, "Expected test map and audio directory");
        multiplayer::Options options; options.map = argv[1]; options.zombieCount = 0;
        options.trees = options.forests = options.cars = false;
        multiplayer::Scene scene(options);
        viewer::Camera camera; camera.setPosition(scene.spawnEye);
        viewer::AudioOptions settings; settings.directory = argv[2]; settings.hrtf = false;
        multiplayer::ClientAudio audio(settings);
        require(audio.enabled(), "Null audio device failed to initialize");
        require(audio.stats().playingStreams == 1 && audio.stats().streamBuffers == 1, "Local wind loop did not start");
        viewer::WeatherState rain;
        rain.rain = 1;
        audio.setWeather(rain);
        const auto wet = audio.stats();
        std::this_thread::sleep_for(std::chrono::milliseconds(950));
        require(wet.streamBuffers == 2 && audio.stats().playingStreams == 2 &&
                    audio.stats().streamFramesRead == wet.streamFramesRead,
                "Packaged rain and wind must survive a stalled frame without any refills");
        audio.setWeather({});
        viewer::CarRadioMix radio;
        radio.speakers.front() = {{}, .18f, 1, true};
        audio.setCarRadios(radio, 5);
        require(audio.stats().playingRadios == 1 && audio.stats().playingStreams == 1,
                "Client did not play the built station alongside wind");
        audio.setCarRadios({}, 6);
        require(!audio.stats().playingRadios && audio.stats().playingStreams == 1,
                "Stopping a car radio must leave wind playing");
        multiplayer::Snapshot initial; initial.tick = 100; initial.missionAttempt = 1;
        auto& self = initial.players.emplace_back(); self.id = 1; self.loaded = 2; self.reserve = 120;
        self.movement.feet = scene.spawnEye - glm::vec3(0, 1.7f, 0); self.movement.grounded = true;
        multiplayer::RemoteSoundCues remoteEvents;
        std::vector<multiplayer::SoundEvent> remoteShots;
        const auto receive = [&](const multiplayer::Snapshot& snapshot) {
            audio.queueRemote(remoteEvents.receive(snapshot, 1, &remoteShots));
        };
        receive(initial);
        multiplayer::WeaponFeedbackPrediction feedback;
        feedback.reconcile(self);
        const auto weaponCommand = [&](const multiplayer::Command& command, double now) {
            const auto result = feedback.advance(command, now, scene.initialWeapons, scene.initialInventory);
            audio.playWeapon(result.sounds);
            return result;
        };
        multiplayer::Command shot; shot.sequence = 1; shot.left = true;
        require(weaponCommand(shot, 0).firearmSlot == 0,
                "Local shot sound and visual feedback used different firing decisions");
        require(audio.stats().effects == 1, "Own shot did not reach playback before server acknowledgement");
        multiplayer::Snapshot next = initial; next.tick = 103;
        next.players[0].resolved = 1; next.players[0].loaded = 1; next.players[0].shots = 1;
        feedback.reconcile(next.players[0]);
        multiplayer::Snapshots snapshots; snapshots.push(next, 0); snapshots.apply(scene, 0);
        receive(next); audio.update(camera, scene, snapshots, 1, .016f, .016);
        require(audio.stats().effects == 1, "Shot confirmation duplicated local playback");
        next.tick = 106;
        next.sounds.push_back({1, 105, multiplayer::SoundKind::shot, 2, 2, camera.position()});
        receive(next); audio.update(camera, scene, snapshots, 1, .016f, .032);
        require(audio.stats().effects == 2, "Remote event did not reach positional playback");
        receive(next); audio.update(camera, scene, snapshots, 1, .016f, .048);
        require(audio.stats().effects == 2, "Repeated remote event duplicated playback");
        next.tick = 107;
        next.sounds.push_back({2, 107, multiplayer::SoundKind::shot, 2, 1,
                               camera.position() + glm::vec3(multiplayer::soundRange + 1, 0, 0)});
        receive(next);
        require(remoteShots.size() == 1 && remoteShots[0].id == 2,
                "An inaudible remote shot lost its visual event");
        audio.update(camera, scene, snapshots, 1, .016f, .056);
        require(audio.stats().effects == 2, "A distant gunshot consumed an audio effect voice");
        multiplayer::Command reload; reload.sequence = 2; reload.reload = true;
        weaponCommand(reload, 1);
        require(audio.stats().effects == 3, "Own reload did not play before server confirmation");
        next.tick = 109; next.explosions.push_back({1, camera.position(), .1f});
        receive(next); audio.update(camera, scene, snapshots, 1, .016f, .064);
        require(audio.stats().effects == 4, "Replicated explosion did not reach playback");

        auto remote = next.players.front(); remote.id = 2;
        remote.movement.feet += glm::vec3(2, 0, 0);
        next.players.push_back(remote); next.sounds.clear(); next.explosions.clear();
        viewer::CropLayout layout;
        auto& scrub = layout.fields.emplace_back();
        scrub.crop = viewer::Crop::Scrub;
        scrub.shrubs.push_back({self.movement.feet,1,1,0});
        scrub.shrubs.push_back({remote.movement.feet,1,1,0});
        viewer::setCropGameplay(std::move(layout),scene.undergrowth,nullptr);
        viewer::FPSController controller;
        auto predicted = self.movement;
        for (int tick=0; tick<3; ++tick) {
            const viewer::UndergrowthMotion before{predicted.feet};
            predicted.feet.x += .05f;
            controller.restoreMovement(predicted);
            audio.localMovement(controller,before,scene.undergrowth,false,self.id);
        }
        require(audio.stats().effects==5,"Fresh movement in scrub must play one local rustle");
        for (int frame = 1; frame <= 60; ++frame) {
            next.tick = 110 + frame;
            next.players[1].movement.feet.x += .05f;
            const double now = .064 + frame / 60.;
            snapshots.push(next, now); snapshots.apply(scene, now);
            audio.update(camera, scene, snapshots, 1, 1.f/60, now);
            if (frame==14) {
                require(audio.stats().effects==6,
                        "Expected one remote rustle before the first footstep with no duplicate local sound");
                scene.undergrowth = {}; // Only footsteps can contribute for the rest of the walk.
            }
        }
        require(audio.stats().effects > 6, "Remote movement did not synthesize local footsteps without sound events");
        // Use exact remote samples so interpolation does not change the test speeds.
        const auto remoteTouchdown = [&](float speed) {
            const auto before = audio.stats().effects;
            for (const bool grounded : {false, true}) {
                multiplayer::Snapshots samples;
                auto sample = next;
                auto& pose = sample.players[1].movement;
                pose.grounded = grounded;
                pose.verticalVelocity = grounded ? 0.f : -speed;
                if (!grounded) pose.feet.y += speed / 60.f;
                samples.push(sample, 1.5);
                samples.apply(scene, 1.5);
                audio.update(camera, scene, samples, 1, 1.f/60, 1.5);
            }
            return audio.stats().effects - before;
        };
        require(remoteTouchdown(.7f) == 0 && remoteTouchdown(4.f) == 1,
                "Only the hard remote landing should play a sound");
        scene.zombies.assets.emplace_back().skeleton.resize(1);
        scene.zombies.instances.emplace_back().removed = true;
        multiplayer::ZombieSetup setup; setup.version = 1;
        snapshots.pushSetups(scene, multiplayer::ZombieSetups{{setup}});
        next.tick = 200;
        auto& zombie = next.zombies.emplace_back();
        zombie.root[3] = glm::vec4(camera.position() + glm::vec3(3, -1.7f, 0), 1);
        snapshots.push(next, 2); snapshots.apply(scene, 2);
        audio.update(camera, scene, snapshots, 1, .016f, 2);
        require(audio.stats().zombieEmitters == std::vector<std::size_t>{0}, "Local sampler did not select an audible tracked zombie");
        audio.update(camera, scene, snapshots, 1, .016f, 12);
        require(audio.stats().zombies == std::vector<std::size_t>{0} && next.sounds.empty(),
                "Ordinary moan needed a server sound event or failed to reach playback");
        require(scene.zombies.behaviors.entries().empty() && scene.zombies.instances[0].heardNoiseRevision == 0,
                "Local moan playback changed gameplay perception");
        scene.zombies.instances[0].removed = true;
        audio.update(camera, scene, snapshots, 1, .016f, 12.1);
        require(audio.stats().zombieEmitters.empty(), "A hidden/dead ambient candidate retained a voice");
        const auto beforeImpact = audio.stats();
        next.tick = 201;
        multiplayer::SoundEvent impact;
        impact.id = 10; impact.tick = 201; impact.kind = multiplayer::SoundKind::impact;
        impact.position = camera.position(); impact.impact.position = impact.position;
        impact.impact.material = viewer::AcousticMaterial::wood;
        next.sounds.push_back(impact);
        receive(next); audio.update(camera, scene, snapshots, 1, .016f, 12.2);
        const auto afterImpact = audio.stats();
        require(afterImpact.impactGenerations == beforeImpact.impactGenerations + 1,
                "Authoritative physical impact did not reach synchronous client synthesis");
        receive(next); audio.update(camera, scene, snapshots, 1, .016f, 12.216);
        require(audio.stats().impactGenerations == afterImpact.impactGenerations &&
                audio.stats().impactCacheHits == afterImpact.impactCacheHits,
                "Repeated authoritative impact triggered playback again");

        // The first snapshot received on retry can already contain a fresh blast
        // alongside the previous attempt's short history of ordinary sounds.
        auto retry = next; retry.tick += 3; ++retry.missionAttempt;
        retry.explosions = {{1, camera.position(), 0}};
        receive(retry);
        receive(next); // Late packet from the previous attempt.
        receive(retry);
        audio.update(camera, scene, snapshots, 1, .016f, 12.25);
        const auto afterRetry = audio.stats();
        require(afterRetry.effects == afterImpact.effects + 1 &&
                afterRetry.impactGenerations == afterImpact.impactGenerations &&
                afterRetry.impactCacheHits == afterImpact.impactCacheHits,
                "Retry must play the new explosion once and keep the old impact silent");

        const auto effects = audio.stats().effects;
        multiplayer::PlayerState previous;
        previous.medical.emplace();
        auto hit = previous;
        hit.medical->addInjury(viewer::PlayerInjury::impact(viewer::InjuryBodyPart::Head,
            viewer::InjuryCause::ZombieGraze, .03f));
        audio.damage(previous, hit);
        require(audio.stats().effects == effects, "A zombie graze must never play a bird impact");
        previous = hit;
        const auto id = hit.medical->addBirdAbrasion(viewer::InjuryBodyPart::Head, .01f, 0);
        audio.damage(previous, hit);
        audio.damage(hit, hit);
        require(audio.stats().effects == effects + 1, "Only a new abrasion should trigger an impact");
        previous = hit;
        hit.medical->addBirdAbrasion(viewer::InjuryBodyPart::Head, .01f, id);
        audio.damage(previous, hit);
        require(audio.stats().effects == effects + 2, "A new contact on an existing abrasion needs impact feedback");
        seatedWeapons(scene,audio);
        settings.enabled = false;
        multiplayer::ClientAudio disabled(settings);
        disabled.setCarRadios(radio, 5);
        require(!disabled.stats().playingRadios, "--no-audio should suppress the car radio");
        multiplayer::WeaponFeedbackPrediction mutedFeedback;
        auto mutedPlayer = initial.players[0]; mutedPlayer.vehicle = 0; mutedPlayer.seat = 0;
        mutedFeedback.reconcile(mutedPlayer);
        const auto mutedShot = mutedFeedback.advance(shot, 0, scene.initialWeapons, scene.initialInventory);
        multiplayer::RemoteSoundCues mutedEvents;
        mutedEvents.receive(initial, 1);
        auto mutedSnapshot = next; mutedSnapshot.tick = 201;
        mutedSnapshot.sounds.push_back({3, 201, multiplayer::SoundKind::shot, 2, 3, camera.position()});
        std::vector<multiplayer::SoundEvent> mutedShots;
        disabled.queueRemote(mutedEvents.receive(mutedSnapshot, 1, &mutedShots));
        disabled.playWeapon(mutedShot.sounds);
        require(mutedShot.firearmSlot == 0, "--no-audio disabled local shot visuals");
        require(mutedShots.size() == 1 && mutedShots[0].source == 2,
                "--no-audio disabled remote shot visuals");
        disabled.update(camera, scene, snapshots, 1, .016f, 2);
        require(!disabled.enabled() && disabled.stats().effects == 0, "--no-audio still played effects");
        std::cout << "Client playback: immediate local actions, remote events, footsteps, ambience and mute passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
