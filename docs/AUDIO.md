# Viewer audio

The viewer uses [OpenAL Soft 1.24.3](https://github.com/kcat/openal-soft/releases/tag/1.24.3)
for positional playback. CMake downloads a pinned, SHA-256-checked archive and
builds it in the build tree. No system OpenAL development package is required.
On Linux it detects available audio backends, including PulseAudio and ALSA.
Their runtime libraries and a working audio session are needed for audible output.
If the output device cannot be opened, the viewer reports that audio is disabled
and continues running.

Playback stays on when you switch to another application. Minimizing the game
or locking the desktop pauses the playback device. Both the session and the
window must be back before audio resumes. The menu keeps its rain playhead.
Gameplay continues during the pause, so the client drops old one-shot effects,
thunder and voice packets. Microphone capture still requires focus.

The client and viewer check the desktop lock state independently of drawing
every 250 ms. Linux uses the [logind session's LockedHint](https://man7.org/linux/man-pages/man5/org.freedesktop.login1.5.html)
through the host's optional libsystemd. Windows uses the
[current session flags](https://learn.microsoft.com/en-us/windows/win32/api/wtsapi32/ns-wtsapi32-wtsinfoex_level1_w).
If lock detection is unavailable at startup, minimizing still works. A failed
check after a confirmed lock keeps audio suspended until an unlock is reported.

```bash
cmake -S . -B build
cmake --build build -j4
./build/godollo_viewer output/godollo.glb --fps
./build/godollo_viewer output/godollo.glb --fps --rain
./build/godollo_viewer output/godollo.glb --audio-dir /path/to/audio
./build/godollo_viewer output/godollo.glb --no-audio
./build/godollo_viewer output/godollo.glb --no-hrtf
```

`--no-audio` creates no playback device. `--no-hrtf` requests ordinary positional
audio. By default the viewer requests HRTF processing, using OpenAL Soft's
embedded dataset; startup prints the actual HRTF state. This uses ordinary stereo
headphones. There is no in-game profile calibration UI yet. OpenAL Soft also
supports [custom HRTF datasets](https://github.com/kcat/openal-soft/blob/1.24.3/docs/hrtf.txt)
through its own configuration.

The in-game **F12 Settings → Audio** tab controls master volume from 0–100%,
with 60% as the default. It applies immediately to every game sound and saves
alongside graphics preferences in `userdata/settings.toml` beside the executable.
Muting this slider does not alter AI hearing; `--no-audio` still skips opening a device.

## Vehicle horns and breaking glass

Tap **K** in the driver’s seat for a short honk or hold it for a longer blast.
You can use the horn while parked and in either camera view. Passenger seats
have no horn control.

Passenger cars share a two-tone horn. Vehicle length and weight set the pitch
and volume, so a small Fiat sounds higher than a large Mercedes. The Ural-4320
has a low air horn and the kei truck has a brighter electric horn. The four
nearest active horns follow their vehicles, fading out from 45 to 60 m.
A tap lasts at least 160 ms during normal driving so it spans several network
updates. The server sends the active state even for a stationary car.
Only the onset produces a gameplay noise, 64 dB at one metre for the Ural
and 60 dB for the others.

A breaking building or vehicle window plays one crack and shower of shards
at the hit pane. Shots, melee and hard physical hits use the same path.
Opening a sash, hitting an already broken pane or loading saved damage is
silent. Dropped glass objects retain their material impact sounds.

### Options for future driving sounds

These are candidates for listening tests. The game does not ship or play
them. Each linked Freesound page lists CC0.

| Effect | Candidate recordings | Suggested controls |
| --- | --- | --- |
| Passenger engine | [microman502’s Elantra](https://freesound.org/people/microman502/sounds/865228/) holds idle and a higher RPM. [YannSauvin’s Ford Ranger](https://freesound.org/people/YannSauvin/sounds/779214/) includes separate engine and exhaust channels. | Crossfade short loops from the same vehicle at idle and under power. Track RPM across shifts, with modest pitch changes within each band. Vary exhaust level with throttle. |
| Heavy diesel | [kyles’s steady diesel](https://freesound.org/people/kyles/sounds/637514/) is a possible idle layer for the Ural. | Pair with a matching loaded recording before covering the full rev range. Silence on stall. |
| Brakes | [WavJunction’s two isolated squeaks](https://freesound.org/people/WavJunction.com/sounds/456764/) | Occasionally play a short squeak as a moving vehicle brakes to a stop. Rearm after it rolls away. |
| Tire slip | [therisingorder’s tire skid](https://freesound.org/people/therisingorder/sounds/271337/) and [johnnydekk’s rubber foley](https://freesound.org/people/johnnydekk/sounds/614627/) | Use tire load and longitudinal or lateral slip. Fade in as grip breaks and out as it returns. Skip airborne wheels. |

[VehicleLayer](../src/vehicle_layer.hpp) exposes powertrain and wheel traction
on the authority. [Multiplayer vehicle snapshots](../multiplayer/protocol.hpp)
carry motion, brake lights and stall state but lack RPM, load and slip.
Those are worth sending as compact values for nearby active cars so a gear
change can lower the engine note even while road speed increases. A brake
light alone cannot distinguish a smooth stop from a skid.

## Car radio

Each car’s radio starts off. From the driver’s seat or any passenger seat,
press **J** to turn on **101.0 FM — Human Music** and press **J** again to
turn it off. Everyone in the car shares the switch. Getting in or out leaves
it as you set it. Starting a fresh race or resetting a mission turns it off.

The cabin mix follows your seat in either camera view. From outside, listen
for the sound coming from the dashboard. With the car shut, the station is
quiet and muffled and fades out by 10 m. Lower a window or open a door to
let more sound through, up to 24 m. The widest opening sets the volume and
clarity. Broken glass counts as a fully open window. A trunk lid has a
smaller effect, and someone in the trunk hears the outside mix.

To lure zombies, lower a window, leave the radio on and slip away out of
sight. Once per simulated second, the standalone game or multiplayer server
checks each playing car against the [zombie hearing grid](VIEWER.md#zombie-crowd).
Active, idle zombies walk toward the nearest audible car and stop beside it.
They react once on approach. If the car goes quiet or moves out of earshot,
they lose interest at the next check. A player sighting takes priority.

This rule is specific to the ongoing broadcast. Individual noises still use
the usual 10% investigation chance. The radio itself doesn't alert dogs or
wake sleeping players.

The build synthesizes a 57-second loop of beeps and electronic woofs with
deliberately late replies. All receivers tune to the same point in the loop.
Multiplayer uses the estimated server time, so late arrivals hear the
broadcast in progress. Clients exchange switch state and play the local
`car_radio.wav`. One mono buffer loads on first use and feeds up to four
simultaneous sources, prioritizing the listener’s car and the loudest nearby
radios. Without OpenAL EFX, distance and openings still control volume.

Master volume and underwater filtering apply locally. The dashboard and
zombie hearing follow the car’s switch even with `--no-audio`, a missing track
or no player within earshot.

## Multiplayer voice chat

The graphical multiplayer client uses Opus 1.5.2 and the existing network
connection for session-wide, non-positional voice. Steam is not required.
The default is **push-to-talk**: hold **V** or **Mouse 4** while speaking.
**F12 → Audio** also offers **Voice activation** and **Off**.

The Audio tab applies and saves incoming voice volume, microphone sensitivity
(linear gain, 0–400%), activation level (-60 to -10 dBFS after gain), and pause
allowance (100–1000 ms). Lower activation levels admit quieter sounds. The default
threshold is -40 dBFS with a 200 ms pause allowance. Activation uses RMS volume,
not speech recognition; there is no noise suppression or echo cancellation yet.
Use a headset when enabling hands-free activation.

**Test microphone** shows the default system input level and activation marker
without transmitting or playing the test back. It stops when leaving the Audio
tab or Settings. The microphone pauses when the window loses focus, when muted,
and while deafened. PTT does not record while its buttons are released.
The microphone device opens lazily; incoming voice still works if capture fails.
`--no-audio` creates neither voice playback nor capture devices.

Microphone and headphone icons beneath the minimap show local mute and deafen
state while at least two players are connected. They hide again when you are
alone on the server. Release the cursor with **Tab** to click them. A green
microphone indicates transmission; slashes indicate disabled states. Deafen also
blocks outgoing voice, and undeafening preserves any explicit microphone mute.
Names below the icons identify current remote speakers. Mute/deafen are local
session controls; they do not change other players' settings.

The client captures mono 24 kHz PCM in 20 ms blocks and encodes at a 24 kbit/s
target. Voice activation retains 60 ms of pre-roll; PTT never sends pre-press
audio. Encoded packets are capped at 240 bytes. The server authenticates the
sender from the joined connection, limits bursts/rate, and relays only to other
joined players. Voice has its own unreliable transport lane and bounded playback
queues, with initial jitter buffering, reordering and brief packet-loss
concealment. Old audio is discarded after stalls. Reliable rosters carry names
only on membership changes; the server does not decode or record voice.
Voice follows wall time during accelerated sleep and never creates AI noise.
Use [matching client and server builds](../multiplayer/README.md).

Implementation is separated into `multiplayer/voice_codec.*` (codec/gating and
jitter), `multiplayer/client/voice.*` (capture/playback),
`multiplayer/server/voice_relay.*` (authenticated rate limiting), and
`src/gui/voice_view.*` (HUD controls). Headless servers do not link Opus or OpenAL.

## Sounds and replacement files

The build copies 63 licensed recordings and five original effects from
`assets/audio/` into `build/audio/`.
Their [credits and licenses](../assets/audio/CREDITS.md) and
[provenance manifest](../assets/audio/sources.json) record every download,
creator, source license, input/output hash, and edit. Most recordings are CC0;
the four weapon shots are CC-BY 3.0 and require the included Michel Baradari
attribution. Credits and the manifest are copied alongside the runtime sounds.
Normal builds do not download audio or require ffmpeg.

`tools/create_audio_assets.py` generates the landing, explosion, car radio and
30-second wind loop. The executable records the absolute build audio
directory, so launching from another working directory still finds the files.
`tools/prepare_audio_assets.py` reproduces the licensed recordings from the cached
sources, with explicit `--download` available for missing inputs. The five
original WAVs are checked in directly.

Use `--audio-dir DIR` to replace the sound directory. Supply these names:

| File | Playback |
| --- | --- |
| `footstep.wav`, `footstep2.wav`, `footstep3.wav`, `footstep4.wav` | Varied player and zombie steps from actual movement |
| `landing.wav` | Original synthesized player landing effect |
| `pistol.wav`, `smg.wav`, `sniper.wav`, `shotgun.wav` | Successful weapon shots, including automatic fire |
| `empty_click.wav` | Empty trigger, at most once per hold; release/press allows another click |
| `reload.wav`, `reload_rifle.wav`, `reload_shotgun.wav` | Successful pistol, SMG/sniper, or shotgun reload |
| `huh.wav`, `intrigued.wav` | Deterministically varied reaction when an idle living zombie accepts a hearing event |
| `chase.wav`, `chase2.wav` | Grunt on acquisition of a full-sight chase target |
| `zombie.wav`, `zombie2.wav`, `zombie3.wav` | Intermittent nearby zombie moans |
| `door_latch.wav` | Successful grab of a fully closed door |
| `door_slam.wav` | Fast closure of a previously opened door |
| `window_break.wav` | A building or vehicle pane shattering |
| `horn_car.wav`, `horn_ural.wav`, `horn_kei.wav` | Seamless mono horn sustain loops |
| `impact_<material>_{hard,soft}.wav` | [Physical impacts](#physical-impact-sounds) by object material and landing surface |
| `rustle.wav`, `rustle2.wav`, `rustle3.wav` | Movement through leafy shrubs, crops, reeds and hedges |
| `dry_rustle.wav`, `dry_rustle2.wav`, `twig_snap.wav` | Dry shrub movement and occasional running cracks |
| `wind.wav` | Soft gusts that fall silent in calm weather |
| `car_radio.wav` | [Human Music](#car-radio) cabin radio loop |
| `rain.wav` | 19-second stereo loop of drops on leaves and pavement during rain |
| `thunder_close.wav`, `thunder_close2.wav` | Sharp claps after nearby lightning |
| `thunder_distant.wav`, `thunder_distant2.wav` | Quieter rolling thunder after distant lightning |

There are no pain, injury, damage, or death audio cues. Reload playback begins
when a reload starts; gameplay timing follows weapon handling and storage access.

All files must be RIFF/WAVE **signed 16-bit PCM**, with sample rates from 8 to
192 kHz. Effects must be **mono** and no longer than ten seconds. Radio requires
mono audio up to 8 MiB of PCM. Ambience can be mono or stereo. Both the radio
and ambience should have a suitable loop boundary. Compressed WAV,
floating-point WAV, MP3, Ogg, and RF64 are not decoded. Missing or unsupported
files produce a diagnostic and disable only that sound.

Short effects are decoded and uploaded once at startup. Repeated footsteps,
shots, and zombie calls share their preloaded buffers; playback does not reopen
those files. Wind and rain recordings up to 3 MiB of decoded PCM each use one
looping OpenAL buffer per recording. This covers both packaged tracks and
keeps playback continuous when a window stops drawing. Larger replacement
recordings stream through four 4096-frame buffers each, about 64 KiB for
stereo. The app refills them during updates and restarts a drained queue.
At 24 kHz that queue holds about 683 ms of audio. A longer frame or disk
stall can cause an audible gap with these larger files.

### Water

A hard entry produces a 68 dB splash at one metre. Walking into water makes
a 51 dB splash. Wading and swim strokes use their own cadence and replace
footsteps. Sprinting increases both the cadence and level. Passive drifting
produces no stroke events. The same events drive zombie hearing, a short
generated mono splash and a local spray effect near the surface. Other
players receive the server's splash events once through the sound history.

When the listener's mouth goes under, the game reduces the master gain to
48% of the selected volume. On devices with OpenAL EFX, a low-pass filter
also softens effects, zombie voices, wind and the radio. Rain and thunder keep their
indoor filters. Surfacing restores the current volume setting, including
changes made while submerged.

### Indoor rain

Wind volume follows gust strength with no minimum level. The wind stream
starts muted and stays silent in still air, including with `--no-weather`
unless wind is explicitly enabled. Rain volume follows precipitation.
Each wet spell opens one rain stream. Dry spells release its
source, buffers and indoor filter. Use `--no-weather` to disable the forecast.
Fixed `--rain` keeps the stream at full rain intensity.

The viewer or multiplayer client checks whether the camera is
inside a building when the rain stream starts and at most ten times per second
afterward. The check works in walking and free-fly modes, including buildings
whose interiors have not streamed in. Open courtyards and positions above
the roof keep the outdoor mix.

Crossing a doorway fades the rain over 0.3 seconds of real time. Indoors the
rain source gain drops from 0.40 to 0.16 (about 8 dB). An OpenAL EFX low-pass
filter further softens the high frequencies. Leaving restores the outdoor
gain and detaches the filter without restarting the recording. Thunder uses
the same doorway fade and filter. If EFX is unavailable the gain fade still
works. Wind and AI hearing are unaffected.

### Thunder

The viewer and multiplayer client use the same strike distance for the bolt
and its sound. Thunder arrives after 1–6 seconds of real time at 343 m/s.
Strikes closer than three seconds use a sharp clap. More distant strikes use
a softer roll. The strike seed selects the take and varies its pitch slightly.
The return stroke and repeated frames of a frozen flash do not retrigger it.
`--no-lightning` suppresses both lightning and thunder.

Only a flash queues thunder. At arrival the client loads one short mono WAV
and samples the listener's current shelter, even if the rain has stopped.
The recording follows the listener indoors and outdoors until it finishes.
Playback releases its source, buffer and filter at the end. At most one
arrival waits while one tail plays, so accelerated sleep cannot queue a
backlog. With no pending or playing thunder there are no thunder clock reads,
audio calls, file reads or indoor checks.

## Bird dives

The targeted player hears a two-note screech, directional wingbeats that grow
louder after commitment and a rush of air on a close pass. Confirmed contact
adds a short impact sound. The four mono effects are generated once at 24 kHz
by [bird_sounds.cpp](../src/bird_sounds.cpp).

[BirdFeedback](../src/boid/dive_feedback.cpp) uses the latest completed flock
tick. Repeated frames stay silent and a delayed update skips missed beats.
Multiplayer confirms impacts from new or extended bird abrasions in the
local player's medical snapshot. Zombie grazes also cause abrasions and carry
a separate cause so they never trigger this sound. These cues add no sound
packets or AI noise events.

## Physical impact sounds

Dropped equippable items, thrown grenades, [interior furnishings](FURNITURE.md),
crates and promoted forest doodads emit impact sounds from Box3D hit events.
Normal approach speed and mass control a compressed gain and sharpness estimate.
Each item's minimum speed and an eight-tick body cooldown exclude resting
contacts. Each event carries its own world-space position, independent of
camera visibility.

All 36 panels of a tent canopy share one impact cooldown. The strongest
panel hit in a physics step supplies the position and surface for one fabric
sound and one AI hearing event. Separate canopies can land simultaneously.

The landing surface selects both the recording and the resonance. Terrain,
roads and other movable props use the soft response by default. Building walls,
floors and ceilings, live doors, car colliders and tree trunks use the hard
response. Scene physics meshes preserve the distinction between terrain and
buildings. Trunk colliders also accept dropped props and grenades, independently
of foliage or rendering visibility.

Each physical item definition selects a `name.acoustics.toml` sidecar.

- Weapons, ammo, equipment and medical items keep these beside their inventory
  definitions in `storage/weapons/`, `storage/ammo/`, `storage/items/` and `storage/medical/`.
- Native furnishings use their prototype IDs in [storage/furniture/](../storage/furniture/).
  A [pillow](../storage/furniture/furniture_pillow.acoustics.toml) uses a quiet,
  nonresonant padded impact. The mug, plate, plant pot, lamp base and bathroom
  fixtures use ceramic contacts with individual sizes and resonance.
- Forest objects use `storage/doodads/{branch,stone,beer_bottle}.acoustics.toml`.
- Loose zombie contents use `storage/props/zombie_contents.acoustics.toml` even after pickup.
- Generic crates and items without a profile use `storage/props/crate.acoustics.toml`.

Each material selects one pair of recordings. Size scales pitch relative
to the pair. These examples show which sound to choose for similar objects.

| Material | Representative drops |
| --- | --- |
| `wood`, `rock` | Chairs and crates, loose stones |
| `glass`, `ceramic` | Beer bottles and Molotovs, crockery and porcelain |
| `soft`, `padded`, `fabric` | Books and packaging, cushions and stuffed toys, loose cloth and canopy panels |
| `plastic`, `rattle` | Bottles, cans and bins, pill bottles with loose tablets |
| `metal`, `brass` | Wrenches and HE grenades (equipped or reserve), loose ammunition |
| `blade`, `tool` | Thin steel blades and utensils, hammers and axes |
| `mechanical`, `electronics` | Firearms and toolboxes, TV and cash register cases |
| `appliance` | Metal cabinets, appliances and sheet metal such as a baking tray |

A liquid container's profile describes its empty shell. The fraction filled
lowers pitch, reduces sharpness and suppresses resonance as the container
fills. The original response returns when emptied. The plastic recording's
rattle also decays faster at low hollowness. The authority sends the adjusted
sound parameters to clients. Mass still includes the liquid for gain and AI
hearing.

```toml
schema_version = 1
material = "glass"
hollowness = 0.55  # 0 solid, 1 strongly resonant
size = 0.80       # Relative acoustic size; larger lowers pitch, range 0.25–4
gain = 0.65       # Playback multiplier, 0–1
min_speed = 0.60  # Normal approach speed in m/s, 0.1–20
noise_db = 43.0   # Gameplay source dB at 1 m for a nominal 1 J impact, 0–90
```

The catalog loads once per physics world. Items retain their definition's
acoustic ID through renames and transfers. Replacing collision shapes after
a change in liquid fill or cloth mass preserves hit events. Uniform doodad
scale also scales acoustic size. Unknown/malformed profiles fail with the file
or profile name; bare synthetic test worlds use the crate defaults.

Punch feedback uses the same positional sound pool. A miss plays a short
filtered air sweep generated once on startup. A hit plays a soft thud,
a raised guard a sharper muffled impact, and an obstacle a harder knock.
Multiplayer uses the confirmed outcome and the existing sound event history
to avoid replaying effects from repeated snapshots.

Audio processing is synchronous and on demand, with no worker or streaming DSP.
Thirty-two preloaded material/surface WAVs provide the bases. On a cache miss, a short
sample is resampled for size, filtered for sharpness/attack, and passed through
three damped resonators for hollowness. Soft landings excite a weaker ring,
especially at high frequencies, and the ring fades faster. A mug keeps its
initial knock without a sustained chime. Both metal recordings have a natural
ring, so playback also shortens their tails for solid tools and retains more
rattle for hollow objects. The hard wood sample combines a wooden floor
contact with a chair knock. The hard packaging sample ends before the
recorded carton bounces, leaving subsequent contacts to physics. Padded
objects use a separate cloth bundle and jacket thud.

OpenAL plays the processed PCM through the positional effect voice pool.
The cache key includes the landing surface and material. Sharpness and
hollowness have eight levels each, and size uses quarter-octave steps.
Gain stays outside the cache key. The cache retains at most 128
variants and never evicts a buffer attached to a voice, even if it is stopped.
At most two variants are generated per audio service interval; additional misses
immediately play the original material/surface recording. No sounds are queued
waiting for computation. `AudioStats` reports cache hits, generations, fallbacks
and the maximum measured synthesis/upload time.

Hearing remains independent of audio settings and cache behavior. The authority
uses a tuned energy proxy `0.5 * mass_kg * approach_speed_m_s²` and
`noise_db + 10 * log10(energy)`, clamped to 0–100 source dB. This is a gameplay
model, not calibrated acoustics. Both zombies and dogs receive these noises even
with playback disabled. Multiplayer sends bounded, deduplicated impact events
with the material/surface and sound parameters; replicas never infer hits from
snapshot pose corrections. Acoustic sidecars participate in content fingerprints
and retain LF line endings.

Newly generated [interior furnishings and crates](FURNITURE.md) can bump
into the floor and one another while the physics simulation settles them.
For each new body, passive contact with static scenery or another untouched
body placed in the same step produces no playback, AI noise or multiplayer
sound event. A grab, push, impulse, repositioning or collision with an outside
moving body restores normal impact processing immediately. The quiet period
ends at first sleep or after three simulated seconds, whichever comes first.
Ordinary dropped items remain audible throughout. Suppressed contacts consume
neither the per-body cooldown nor a playback slot.

See [credits and source crops](../assets/audio/CREDITS.md#material-impact-recordings).
The source pairs represent different objects and were selected from their stated
surface descriptions; they still need listening/timbre review on an audio device.

## Listener and voice selection

The listener follows the camera's **eye position**, forward vector, and camera
up vector after movement in both free-fly and walking modes, including look
pitch and stance changes. World positions remain X east, Y up, Z south in meters;
there is no additional axis flip. Camera mode changes and teleports do not cause
Doppler pitch spikes. The master gain defaults to 0.6.

There are separate fixed pools of **24 short-effect sources** and **eight zombie
sources**, plus four radio sources, four horn sources and separate wind and rain streams. World effects can replace a
farther world effect but cannot evict the player's attached gunfire/reload sounds.
Sustained local effects reuse the pool when full.

Zombie selection queries the existing living-body spatial index at 5 Hz, then
reserves the closest eight voice positions within **40 meters**, using exact 3D
distance and stable ID tie-breaking. Calls originate 1.5 m above the feet.
Selected positions, range, and corpse/removal eligibility update every frame.
This does not depend on frustum culling, render LoD, or an activated AI behavior
object. Distance attenuation uses an inverse distance model with a three-meter
reference distance. Walls do not currently occlude playback, and there is no
automatic room reverb.

Vocals are **one-shots**, not continuously looping voices. Initial ordinary calls
are staggered by 2–9 seconds; subsequent calls start 8–18 seconds apart.
A fixed hash of the stable zombie ID and event/call count selects recordings and
small pitch variations without changing gameplay RNG. Chase-start grunts can
interrupt hearing reactions; hearing reactions can interrupt ordinary moans.
Ordinary calls never interrupt a reaction. Reactions older than 0.3 simulation
seconds are discarded rather than replayed when a zombie enters audible range.
Accepted hearing and chase-acquisition counters are presentation notifications;
remaining in a behavior state cannot repeat them each frame. Attack/chase range
transitions do not count as acquiring a new target.

Zombie footsteps use the actual locomotion clock and foot displacement, with
roughly 0.8 m walking and 1 m running strides. They are quieter than the player's
steps, use the shared four recorded variations, and originate at the zombie feet.
Only the selected nearby zombies generate these cues. Blocked or stationary
zombies, teleports, and corpses do not produce catch-up footsteps.

Door audio observes nearby physics poses without changing physics. Grabbing a
door within 0.025 radians of closed plays a latch click. A slam requires opening
past 0.12 radians, crossing back into the 0.035-radian closed region at a closing
speed of at least 0.8 rad/s, and a 0.4-second debounce. Slowly closing doors,
initially closed doors, and closed-stop jitter stay silent. The last pre-impact
angular speed also counts because the hinge solver can clamp the final sample.
The same detector runs on authoritative fixed physics steps for gameplay noise,
independently of audio settings and camera distance. Source level is
`min(70, 60 + 20 * log10(closing_speed / 2))` dB at one metre: roughly 54 dB
at 1 rad/s, 60 at 2 rad/s, and 66 at 4 rad/s. Playback gain scales with speed too.
Closures below 0.8 rad/s emit no event. A broken restraint has no closed stop
and cannot produce these slam events.

Breaking a door restraint emits one **75 dB player-only** event. Zombie strike
contacts with a player or solid scene geometry also emit player-only impacts,
with 55 dB at 2 m/s and a 70 dB cap; contact speeds below 0.8 m/s are silent.
Animation alone, missed swings and visibility-only rejection do not emit impacts.
Physical attacks use actual hit events from the shared physics world.
Physical items struck by living attack bodies also emit player-only noise. These
events reuse wood/soft material impact playback and cannot feed back into AI
hearing; replicated door state never originates authoritative noise.

## Spray paint

The [spray can](VIEWER.md#spray-paint) plays a loop of filtered noise generated
in `src/audio.cpp`. Up to four nearby nozzles have independent positional voices.
Local feedback follows input prediction and remote playback follows each player's
replicated nozzle state. The simulation emits a 37 dB hearing event at the
sprayer when spraying begins and about every quarter second while it continues,
even if the paint misses the wall. Empty cans are silent.

## Gameplay hearing stays independent

### Undergrowth contact

Only walking-mode players produce foliage contact events. The
`UndergrowthIndex` includes marked forest shrubs and individual mapped
scrub bushes. Trees and bare dry-tree assets are excluded. Shrub contact
uses an ellipse occupying 85%
of the local card width/depth and the shrub's vertical extent, transformed into
world space. For [mapped fields, reeds and hedges](../assets/crops/README.md#movement-and-explosions),
the player brushes terrain-fitted strips and the dense bases of wheat and
hedges. This uses the same bounded cell cache as zombie sight. The player
radius and stance height expand contact conservatively. Contact is independent
of camera distance, wind and cosmetic blast deformation.

Each player's emitter batches actual swept movement at 20 Hz. Straight segments
coalesce; turns retain their separate sweeps so a shortcut cannot cut a corner
through foliage. BVH queries visit only nearby volumes. Overlapping plants share
one cadence, with at least 0.65 m of foliage travel between continuing bursts
and at least 0.25 s between any bursts. Initial contact requires 5 cm of travel.
There are no catch-up bursts: jumps, teleports, discontinuous corrections and
stalls over 0.2 s clear pending contact. Brief stationary samples between physics
steps preserve paths for high-refresh rendering; 80 ms without movement clears
them. Standing still and free-fly movement stay silent.

The three leafy and two dry recordings last 0.34–0.42 s; a separate twig snap
lasts 0.16 s. Selection and small pitch changes use the event counter. Stopping
or leaving schedules no new sounds; the current one-shot finishes naturally.
No per-shrub loop or per-contact file decoding is created. Existing fixed effect
voice limits apply.

Mapped plants use the leafy walk/run levels of 45/46 dB at one meter.
A stable 25% subset of generated forest shrubs is tagged dry independently of
position, size or forest visibility. Dry walk/run rustle is 47/49 dB.
Every third running dry contact, offset by player ID
in multiplayer, produces a 52 dB twig snap. Crouching reduces noise by 6 dB and
prone movement by 10 dB. These are game tuning values, separate from audio gain.

Single player routes each event independently to playback and zombie hearing.
Multiplayer servers calculate contact and AI noise from authoritative movement.
Graphical clients play contacts from fresh local prediction and interpolated
remote movement. Reconciliation replays stay silent. Clients send no rustle
events to the server. `--no-audio` disables playback without changing hearing.
Multiplayer packages include the runtime WAVs, their credits and the
dynamically linked OpenAL library.

Build `benchmark_undergrowth` explicitly to measure the CPU detector without
audio mixing, AI hearing, physics or rendering. With no arguments it uses
40,000 synthetic shrubs. Optional arguments are a map GLB, its tree-instance
manifest and a runtime forest configuration; those are loaded read-only.

```bash
cmake --build build --target benchmark_undergrowth -j4
./build/benchmark_undergrowth
```

On 2026-10-19, a Release build on Ryzen 5 7535HS measured the current map's
26,099-shrub index at 8.2 ms to build. Seven paired runs, each with 600 warmup
and 12,000 measured 60 Hz ticks, compared an empty index with contact enabled.
Moving paths sampled eight shrub locations; medians of run means added about
0.21 microseconds/tick for one player and 1.6 microseconds/tick for eight players.
Idle overhead was about 0.006/0.02 microseconds respectively. These are detector
costs, excluding AI hearing, OpenAL mixing, physics, scene loading and rendering;
they are not a whole-game FPS benchmark.

## Simulation and playback separation

`NoiseEvent` retains simulation position and game-tuned decibels. Footstep and
landing events also identify their action, so presentation can select a sound
without interpreting [AI hearing levels](VIEWER.md#zombie-crowd). The audio backend has no dependency on
hearing thresholds or AI state and never calls `ZombieLayer::makeNoise`.

Muting, missing files, playback voice limits, and device failures cannot suppress
AI noise. Conversely, playing a gunshot, reload, or zombie sound does not itself
create an AI hearing event. Standalone and multiplayer firearm handlers separately
emit AI noise for accepted shots, independently of playback.

`NoiseEvent::audience` separates ordinary gameplay noise from `playersOnly`
events. Both zombies and dogs reject player-only events before hearing logic.
All authoritative gameplay noises also test sleeping players and automatic
guards at their **ear positions** using the same distance attenuation. A
received level **strictly above 30 dB** wakes the whole group and restores normal
time; a 60 dB slam therefore wakes a player within about 32 metres. Walls do not
attenuate this distance-only model. A player hearing a bang does not create a
second sound event. Rendering, audio gain, muting and unavailable sound files
cannot change the wake-up decision.

## Multiplayer playback

The graphical game client shares the same clips, HRTF playback, 24-effect pool,
eight zombie voices and 40 m one-shot range. Horns follow the replicated
vehicle switches out to 60 m. Wind and rain stream locally.
`--no-audio` skips playback and audio candidate queries; AI hearing is unchanged.

Own firearm shots, reloads and empty clicks use presentation-only prediction.
These sounds also play for drivers and passengers in either vehicle camera mode.
The predictor tracks pending magazine consumption and weapon cooldowns, shares
the authoritative reload eligibility calculation, and retires predictions when
commands are acknowledged. It never changes gameplay ammo or hit results.
Confirmation and movement reconciliation never replay sounds. A rejected
prediction may already have been heard. The same local decision also starts
firearm recoil, muzzle light and predicted bullet mist, even when audio is muted;
damage, wounds and ragdolls remain authoritative.

Own footsteps, landings, door latches and foliage contacts also play locally.
Only fresh movement advances the step timer. Replaying inputs after a server
correction preserves its phase. Footsteps share the locomotion planner’s
base cadence, including shorter sideways strides. Rendered foot placement
can vary on stairs, slopes and turns. Crouched and prone movement is silent
for footsteps, while splashes, landings and rustling remain audible.
Other players' footsteps/landings and foliage contacts are reconstructed from
interpolated movement, with initial baselines and teleport/vehicle resets.
For remote landing playback the last airborne velocity approximates the impact.
Local prediction and the server use the measured speed before ground contact.
Small settling motions produce no landing cue. Audible landings retain the same
playback gain regardless of how far the simulation noise travels.
No movement-sound packets are sent.

Every 0.2 s, the client samples at most ten tracked zombie IDs to fill a small
audible candidate set. Candidates stay while alive and within range, so moving
the sample cursor cannot constantly restart moan timers. The existing local
scheduler chooses ordinary moans and zombie footsteps. This is approximate
selection rather than an exact nearest-population query; a sparse random sample
can leave audible actors silent temporarily. Moans never enter the protocol.

Server sounds cover remote firearm shots/reloads, door latches, and actual
zombie hearing/chase reactions. Gameplay records bounded reaction notifications
where they occur; there is no extra population scan. A history of at most 128
events repeats for 30 server ticks (0.5 s) in snapshots. Gunshot events reach all
other players to animate their remote guns and muzzle lights; their sounds keep
the 40 m hearing range. Other event kinds are selected within 40 m of each
listener. An originating player never receives its own predicted actions.
Clients deduplicate event IDs, suppress pre-join history, and discard events more
than 18 ticks (0.3 s) old in the newest accepted snapshot. A receive backlog is
coalesced before playback. Remote shot sound, recoil and flash share one
deduplicated receipt on the buffered player playback timeline. Sounds expire
when packet loss outlasts that short history. Door slams use the existing
angle/speed tracker. These are presentation cues, independent of AI noise
and perception.

Use matching builds of the [multiplayer client and server](../multiplayer/README.md).
World audio uses positional distance attenuation. The car radio estimates
cabin isolation from panel state alone. Walls and room acoustics have no effect.

### Grenade explosions across mission attempts

[Restarting a scenario](../multiplayer/server/world_mission.cpp) recreates the
grenade system and starts its IDs at 1. If the client remembered ID 5 across
attempts, it would silence explosions 1 through 5 on the retry.

[RemoteSoundCues](../multiplayer/client/sound_cues.cpp) therefore tracks the
highest explosion ID seen **per mission attempt**. It rejects older snapshots
before checking `missionAttempt`. When the attempt changes, the client clears
that maximum so a fresh blast in the first retry snapshot can play. It keeps
the history of ordinary sounds because their IDs span the session. This costs
one extra 32-bit client field and a few comparisons, with no extra network traffic.

A campaign can resume the same field with a recent explosion still visible.
On the first snapshot of a new campaign attempt, the client converts blast
age to ticks and skips blasts that already existed at the last accepted tick.
This works because the [server](../multiplayer/server/world.cpp) advances
blast ages and server ticks together through briefing, even while the campaign
calendar pauses. Revisit this check if blast ages ever use campaign time.

Keeping only the highest ID assumes explosions arrive in throw order.
The [grenade system](../src/grenades.cpp) assigns IDs at launch, and all HE grenades
currently share a [three-second fuse](../storage/weapons/he_grenade.gameplay.toml).
With different fuses, grenade 2 could detonate first and silence grenade 1
in a later snapshot. If detonation order can change, track individual IDs
for the lifetime of the replicated explosion history instead.

## Checks and code

```bash
ctest --test-dir build -R '^viewer_(audio.*|radio_audio|rain_audio|scene_audio|context_action|weapons|player_noise|zombie_behavior)$' --output-on-failure
ctest --test-dir build -R '^multiplayer_(sounds|client_audio|game_sessions|client_weapons|vehicles|vehicle_playback|vehicle_replication|racing)$' --output-on-failure
.venv/bin/python -m unittest discover -s tests -p 'test_audio_assets.py' -v
```

The backend tests use OpenAL Soft's **null output**, so no audio device or display
is required. They check camera coordinates/orientation, fixed voice limits,
nearby priority, HRTF initialization, preload reuse, pause and resume across
overlapping lock and minimize events, continuous short loops and bounded streaming
after an underrun. The radio test uses OpenAL Soft loopback to check stereo direction,
window muffling, and synchronization on a late join. The rain test measures low and high
tones while entering and leaving shelter. It also checks the four thunder
recordings, arrival timing, shelter gain and cleanup. A separate process tests fallback
when no device is available. Scene tests check corpse removal, neighborhood
changes, movement playback without zombies,
and independent AI hearing with audio enabled and muted. Decoder tests use small
synthetic WAVs, including malformed and truncated files. Pure cue tests check
reaction freshness/variation, movement footsteps, and slam hysteresis/debounce.
The offline asset check verifies complete credits, hashes, and decoded PCM.
These checks do not replace a headphone listening check for perceived direction
or asset quality.

- `src/audio_wave.hpp/.cpp`: PCM16 parsing and incremental reading.
- `src/audio.hpp/.cpp`: OpenAL device/context lifetime, preloaded buffers, sources,
  listener, voice priority, and streaming queues.
- `src/audio_suspension.hpp/.cpp` monitors the desktop lock and controls device suspension.
- `src/weather_shelter.hpp/.cpp` controls rain and thunder gain and treble at doorways.
- `src/thunder_audio.hpp/.cpp` schedules and plays thunder from local lightning.
- `src/vehicle_radio.hpp/.cpp` selects cabin and nearby dashboard sources.
- `src/vehicle_horn.hpp/.cpp` handles horn timing, model tuning and source selection.
- `src/radio_audio.hpp/.cpp` keeps those sources on the broadcast clock.
- `src/scene_audio.hpp/.cpp`: Camera/gameplay routing and indexed zombie selection.
- `src/zombie_audio.hpp/.cpp`: Deterministic reaction, moan, and footstep scheduling.
- `src/door_slam.hpp/.cpp`: Shared closure thresholds and speed-scaled slam levels.
- `src/door_audio.hpp/.cpp`: Nearby playback tracking using the shared slam detector.
- `src/undergrowth.hpp/.cpp`: Indexed contact volumes, swept movement and AI noise events.
- `src/undergrowth_audio.hpp/.cpp`: Recorded shrub effect selection and playback.
- `multiplayer/client/audio_playback.hpp/.cpp`: Local playback and bounded ambient candidates.
- `multiplayer/client/weapon_audio.hpp/.cpp`: Weapon-to-clip mappings.
- `multiplayer/client/weapon_feedback.hpp/.cpp`: Shared immediate shot/reload prediction.
- `multiplayer/client/remote_weapon_playback.hpp/.cpp`: Event-timed remote guns and muzzle lights.
- `multiplayer/client/sound_cues.hpp/.cpp`: Repeated snapshot event filtering/deduplication.
- `multiplayer/server/sounds.hpp/.cpp`: Bounded authoritative event history and observer filtering.
- `tools/create_audio_assets.py` generates the original effects, ambience and radio.
- `tools/prepare_audio_assets.py`: Hash-checked recording preparation.
- `assets/audio/`: Curated WAVs, credits, and provenance manifest.

OpenAL Soft is LGPL-2.0-or-later and is linked as a shared library by default.
Its embedded SADIE II HRTF data is Apache-2.0. Preserve the upstream `COPYING` and
`LICENSE.Apache-2.0.txt` notices when redistributing the library/data.
