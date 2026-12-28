# Sound effect credits and licenses

The 63 licensed recordings and five original effects are repository inputs. Keep this file with the sounds
when distributing them. The weapon shots require attribution under CC-BY 3.0;
the other third-party recordings are CC0. Original source licenses were checked on
2026-10-15. The shrub and twig recordings were checked on 2026-10-19, impact
recordings on 2026-11-05 and 2026-12-19, and thunder on 2026-12-10.
Source URLs, download URLs, original SHA-256 hashes, crop parameters,
and final WAV hashes are recorded in [sources.json](sources.json).

## Required attribution: weapon shots

**Chaingun, pistol, rifle, shotgun shots — Michel Baradari (apollo-music.de),
submitted by qubodup.**

- Source: <https://opengameart.org/content/chaingun-pistol-rifle-shotgun-shots>
- License: [Creative Commons Attribution 3.0 Unported](https://creativecommons.org/licenses/by/3.0/).
- Files used: `shots/pistol.wav`, `shots/cg1.wav`, `shots/rifle.wav`,
  `shots/shotgun.wav` from `shots.7z`.
- Outputs: `pistol.wav`, `smg.wav`, `sniper.wav`, `shotgun.wav`.
- Changes: shortened one-shot excerpts, mono downmix, resampling to 48 kHz,
  peak normalization, and short boundary fades. The SMG uses the pack's chaingun
  shot as a prototype automatic-weapon sound; it is not a recording of a specific
  SMG model. Rifle/shotgun excerpts shorten the embedded mechanical tails.

The original archive's `shots/info.txt` also identifies Michel Baradari and
CC-BY 3.0. Attribution does not imply endorsement of this project.

## CC0 recordings

All entries below use [CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/).
Credits are retained for provenance even where attribution is not required.

| Outputs | Work and creator | Source |
| --- | --- | --- |
| `huh.wav` | **huh.wav — TripleDStudios8** | [Freesound 194467](https://freesound.org/people/TripleDStudios8/sounds/194467/) |
| `intrigued.wav` | **intrigued — andrutzab** | [Freesound 337615](https://freesound.org/people/andrutzab/sounds/337615/) |
| `zombie.wav`, `zombie2.wav`, `zombie3.wav` | **Zombie moans — Darsycho** | [OpenGameArt](https://opengameart.org/content/zombie-moans) |
| `chase.wav`, `chase2.wav` | **80 CC0 creature SFX — rubberduck**, members `grunt_01.ogg` and `grunt_03.ogg` | [OpenGameArt](https://opengameart.org/content/80-cc0-creature-sfx) |
| `footstep.wav`, `footstep2.wav`, `footstep3.wav`, `footstep4.wav` | **Fantozzi's Footsteps (Grass/Sand & Stone) — Fantozzi**, curated by qubodup; Stone L1/R1/L2/R2 | [OpenGameArt](https://opengameart.org/content/fantozzis-footsteps-grasssand-stone) |
| `door_latch.wav`, `door_slam.wav` | **Door Open, Door Close Set — qubodup**, `DoorOpen01` and `DoorClose01` | [OpenGameArt](https://opengameart.org/content/door-open-door-close-set) |
| `reload.wav`, `reload_rifle.wav`, `reload_shotgun.wav` | **Gun reload sounds — SpringySpringo** | [OpenGameArt](https://opengameart.org/content/gun-reload-sounds) |
| `empty_click.wav` | **Gun reload, lock or click sound — pauliuw** | [OpenGameArt](https://opengameart.org/content/gun-reload-lock-or-click-sound) |
| `rustle.wav`, `rustle2.wav`, `rustle3.wav`, `dry_rustle.wav`, `dry_rustle2.wav` | **Rustling leaves — Kinoton**, reed-mat foliage foley | [Freesound 347557](https://freesound.org/people/Kinoton/sounds/347557/) |
| `twig_snap.wav` | **Twig Snap — Allan Legemaate (alegemaate)** | [Freesound 364699](https://freesound.org/people/alegemaate/sounds/364699/) |
| `thunder_close.wav` | **Thunder, Close — Fission9** | [Freesound 505113](https://freesound.org/people/Fission9/sounds/505113/) |
| `thunder_close2.wav` | **Thunderclap — Fission9** | [Freesound 534023](https://freesound.org/people/Fission9/sounds/534023/) |
| `thunder_distant.wav` | **Distant Thunder 1 — Fission9** | [Freesound 581122](https://freesound.org/people/Fission9/sounds/581122/) |
| `thunder_distant2.wav` | **Distant Thunder isolated.wav — dr19** | [Freesound 414064](https://freesound.org/people/dr19/sounds/414064/) |

The Freesound inputs are the public **high-quality MP3 previews**, not the
login-only original WAV downloads. Their pages explicitly label the sounds
Creative Commons 0. The local ignored source cache retains the license-page HTML
snapshots; their hashes are included in the manifest. `intrigued` contains many
takes across about 19 seconds; only the first isolated reaction is used.
The foliage foley supplies five short 0.34–0.42-second bursts, with crisper
excerpts used for dry undergrowth; the twig snap is a separate 0.16-second clip.

All selected clips were decoded, downmixed to mono, resampled to 48 kHz PCM16,
cropped as listed in the manifest, peak-normalized, and given a 5 ms fade-in and
15 ms fade-out. Playback applies separate category gains and small pitch
variations; the repository files retain the processing above.

Only moans and explicitly labeled **grunt** members are used for zombie vocals.
No hurt, pain, injury, death, or damage reactions are selected or triggered.

## Other downloads considered

**Zombies Sound Pack — artisticdude**, [OpenGameArt](https://opengameart.org/content/zombies-sound-pack),
CC0. `zombies.zip` was downloaded for consideration and is documented in the
manifest, but none of its clips are shipped or referenced. Its numbered files do
not distinguish ordinary vocalizations from hurt/death clips, so the selected
moan/grunt sources above provide clearer separation. Archives may contain unused
material; preprocessing extracts only the members explicitly listed for use.

The male death/pain and female hurt packs suggested for consideration are not
downloaded or used.

The earlier hard wood effect used mitmy's CC0 wooden stick recording
([Freesound 186909](https://freesound.org/people/mitmy/sounds/186909/)).
The current mix uses a piece of wood and a chair. The manifest retains
the stick's provenance as an unused source.

## Material impact recordings

All 32 impact effects use recordings released under
[CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/).
The sources in the first table were checked on 2026-11-05. The Freesound
inputs are public high-quality MP3 previews; the wooden-chair source is the
original WAV. Crops, download hashes, source-page evidence and output hashes are
recorded in `sources.json`, using the same offline preparation tool as above.

| Outputs | Creator and recording | Source |
| --- | --- | --- |
| `impact_metal_soft.wav`, `impact_metal_hard.wav`, `impact_tool_hard.wav` | imnotdubMass — metal hanger bar dropped onto carpet, separate takes | [Freesound 679994](https://freesound.org/people/imnotdubMass/sounds/679994/) |
| `impact_metal_hard.wav` | rifualk — iron ring hitting concrete | [Freesound 613466](https://freesound.org/people/rifualk/sounds/613466/) |
| `impact_wood_soft.wav`, `impact_wood_hard.wav` | Joseph SARDIN — wooden chair falling onto carpet, separate takes | [BigSoundBank 0516](https://bigsoundbank.com/wooden-chair-falling-on-carpet-s0516.html) |
| `impact_glass_soft.wav`, `impact_glass_hard.wav` | ventousawins — glass bottle placed on cloth-covered and bare wood | [Freesound 681410](https://freesound.org/people/ventousawins/sounds/681410/) |
| `impact_rock_soft.wav` | dichardson — stone dropped onto grass | [Freesound 570976](https://freesound.org/people/dichardson/sounds/570976/) |
| `impact_rock_hard.wav` | Fenodyrie — brick hitting concrete | [Freesound 565914](https://freesound.org/people/Fenodyrie/sounds/565914/) |
| `impact_soft_soft.wav` | cmorris035 — hardcover book tossed onto a bed | [Freesound 319153](https://freesound.org/people/cmorris035/sounds/319153/) |
| `impact_soft_hard.wav` | VSokorelos — cardboard box dropped onto concrete | [Freesound 346169](https://freesound.org/people/VSokorelos/sounds/346169/) |

### Fabric, brass, plastic, electronics and appliance impacts

The following 11 Freesound recordings were checked on 2026-12-19. All use
[CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/).
The outputs combine cropped recordings at the relative levels in
[`sources.json`](sources.json). The same mono conversion, normalization and
boundary fades apply to each finished mix.

| Outputs | Creator and recording | Source |
| --- | --- | --- |
| `impact_fabric_soft.wav` | Wigglesworth — dropping fabric onto floor | [Freesound 768130](https://freesound.org/people/Wigglesworth/sounds/768130/) |
| `impact_fabric_hard.wav` | zembacraftworks — Canvas Dropcloth Snap 1 | [Freesound 428337](https://freesound.org/people/zembacraftworks/sounds/428337/) |
| `impact_fabric_hard.wav`, `impact_brass_soft.wav`, `impact_glass_soft.wav` | coldvet — plastic drop on carpet.wav | [Freesound 503204](https://freesound.org/people/coldvet/sounds/503204/) |
| `impact_brass_soft.wav`, `impact_brass_hard.wav` | GryffDavid — Bouncing Shell Casings (Various Sizes) | [Freesound 318964](https://freesound.org/people/GryffDavid/sounds/318964/) |
| `impact_plastic_soft.wav`, `impact_ceramic_soft.wav`, `impact_blade_soft.wav`, `impact_rattle_soft.wav` | dinoroki — Lightweight Items of Different Materials Being Dropped onto a Carpeted Floor | [Freesound 680445](https://freesound.org/people/dinoroki/sounds/680445/) |
| `impact_plastic_soft.wav`, `impact_plastic_hard.wav`, `impact_rattle_hard.wav` | Khensi — OBJBtl-INT_Plastic Bottle Falling _Khensani_OwSFX | [Freesound 708647](https://freesound.org/people/Khensi/sounds/708647/) |
| `impact_plastic_hard.wav` | j1987 — jug_impacts.wav | [Freesound 178840](https://freesound.org/people/j1987/sounds/178840/) |
| `impact_electronics_soft.wav` | imnotdubMass — Controller Drop | [Freesound 679990](https://freesound.org/people/imnotdubMass/sounds/679990/) |
| `impact_electronics_soft.wav`, `impact_electronics_hard.wav`, `impact_appliance_soft.wav` | LampEight — Desktop lifts + slam 2.wav | [Freesound 123627](https://freesound.org/people/LampEight/sounds/123627/) |
| `impact_electronics_hard.wav`, `impact_appliance_soft.wav`, `impact_appliance_hard.wav` | craigsmith — R09-01-Metal Door Slam.wav | [Freesound 483191](https://freesound.org/people/craigsmith/sounds/483191/) |
| `impact_appliance_hard.wav` | LampEight — Desktop life + slam.wav | [Freesound 123626](https://freesound.org/people/LampEight/sounds/123626/) |

### Padding, ceramics, blades, tools, mechanical parts and loose contents

These 14 additional Freesound recordings were checked on 2026-12-19 and
are released under [CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/).
The table includes layers used to retune wood, stone and packaging.

| Outputs | Creator and recording | Source |
| --- | --- | --- |
| `impact_wood_hard.wav`, `impact_tool_hard.wav` | vibe_crc — piece_of_wood_thrown_or_dropped.wav | [Freesound 59319](https://freesound.org/people/vibe_crc/sounds/59319/) |
| `impact_rock_soft.wav`, `impact_rock_hard.wav` | kasparsj — impact-stone-heavy.wav | [Freesound 513694](https://freesound.org/people/kasparsj/sounds/513694/) |
| `impact_soft_hard.wav` | buzbe20 — book hits floor.wav | [Freesound 389757](https://freesound.org/people/buzbe20/sounds/389757/) |
| `impact_padded_soft.wav`, `impact_padded_hard.wav` | lipalearning — soft impact.wav | [Freesound 427973](https://freesound.org/people/lipalearning/sounds/427973/) |
| `impact_padded_soft.wav`, `impact_padded_hard.wav`, `impact_tool_soft.wav` | Kataoneon — Dull Thud | [Freesound 789096](https://freesound.org/people/Kataoneon/sounds/789096/) |
| `impact_ceramic_soft.wav`, `impact_ceramic_hard.wav` | Nightflame — cup_02.wav | [Freesound 368613](https://freesound.org/people/Nightflame/sounds/368613/) |
| `impact_ceramic_hard.wav` | kikuchiyo — ceramicCups7.wav | [Freesound 214193](https://freesound.org/people/kikuchiyo/sounds/214193/) |
| `impact_blade_soft.wav`, `impact_blade_hard.wav` | Christopherderp — Dropping Sword 2 | [Freesound 342453](https://freesound.org/people/Christopherderp/sounds/342453/) |
| `impact_blade_hard.wav` | dbstein — Knife dropping light | [Freesound 700855](https://freesound.org/people/dbstein/sounds/700855/) |
| `impact_tool_soft.wav` | AwenAudio — AAD SWORD FALL ON DIRT | [Freesound 815415](https://freesound.org/people/AwenAudio/sounds/815415/) |
| `impact_mechanical_soft.wav` | MTJohnson — GUN DROP.wav | [Freesound 426313](https://freesound.org/people/MTJohnson/sounds/426313/) |
| `impact_mechanical_soft.wav`, `impact_mechanical_hard.wav` | serøutōnin--deprivəd — Rifle dropped on floor 3x | [Freesound 675009](https://freesound.org/people/ser%C3%B8ut%C5%8Dnin--depriv%C9%99d/sounds/675009/) |
| `impact_mechanical_hard.wav` | Nox_Sound — Foley_Object_Toolbox_Metal_Drop_Mono.wav | [Freesound 556648](https://freesound.org/people/Nox_Sound/sounds/556648/) |
| `impact_rattle_soft.wav`, `impact_rattle_hard.wav` | FOSSarts — two shakes of a pill bottle - 1 | [Freesound 762399](https://freesound.org/people/FOSSarts/sounds/762399/) |

### Mixing notes

For hard landings, the metal impact combines a strike from the hanger bar
recording with the quieter ring of iron on concrete. The wood impact mixes
a single piece of wood hitting a floor with a lower knock from a chair.
The manifest records both start times and the relative peak level before
normalization for each mix.

These are representative material and surface sounds. The soft-material pair
uses books and a cardboard box. Padding combines a cloth bundle with a muted
jacket thud. Mechanical impacts combine gun and toolbox contacts. The
glass recording describes both surfaces.
The early muted and later bare-table takes supply the two crops. Brass uses
different stretches of bouncing cases, with a damped carpet tap on soft
landings. Electronics and appliances use separate mixes of controller,
computer case and door contacts to suggest loose parts and heavy panels.

## Original effects

The project generated five effects with OpenAI Sound. Their edited PCM files
are the build inputs. The `originals` list in [sources.json](sources.json)
records the edits, frame counts and shipped hashes separately from downloads.

- `rain.wav` combines close drops on leaves and pavement with a quieter shower.
  The stereo loop overlaps its ends and rolls off the high frequencies.
- `horn_car.wav` layers two pitches from one electric car horn.
  `horn_ural.wav` uses a low air horn and `horn_kei.wav` a small electric disc horn.
  The mono loops crossfade matching sections of the sustained notes over 52 ms.
- `window_break.wav` layers a lower-pitched crack under a cascade of shards.

## Rebuilding the licensed WAVs

The ignored download cache is `data/tmp/audio-sources/`. Normal viewer builds
copy the checked-in WAVs and need no sound downloads, ffmpeg, or archive tools.
To reproduce the edited assets, install ffmpeg and use the existing CMake:

```bash
# Offline: requires the original files already in the source cache.
python3 tools/prepare_audio_assets.py
# Explicitly download missing, hash-checked inputs, then prepare them.
python3 tools/prepare_audio_assets.py --download
```

Preprocessing checks source hashes before extracting or decoding. It prepares and
validates all clips before replacing individual output files atomically. The
manifest's output hashes identify the shipped files; ffmpeg decoder/resampler
versions may produce slightly different samples when rebuilding from scratch.
Review edits and refresh the recorded output metadata when intentionally changing
the preparation recipe.

The build generates the landing, explosion, wind and `car_radio.wav`
with `tools/create_audio_assets.py`. The Human Music broadcast uses original
synthesized beeps and woofs. None of these sounds use downloaded samples.
