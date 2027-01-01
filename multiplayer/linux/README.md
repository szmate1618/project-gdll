# Linux game application

[Experimental instant replay](REPLAY.md) uses the bundled FFmpeg libraries.
Press **F11** to save up to 60 seconds of clean gameplay and compressed
HUD data for future compositing. **Shift+F11** saves a single video with
the HUD and reticle baked in. **F6** toggles recording. Clips are silent
and stored in `userdata/replays/` beside the executable.
Each clip includes a local `performance.csv` with frame times matched to
the video.

During the private beta, **GodolloCrashReporter** starts with the game to
save local crash dumps. Change this in **Settings → Privacy** and restart.
If the helper fails to start you can keep playing. The game keeps the last
five logs and up to three recent dumps in `userdata/diagnostics/`.
Diagnostic logs include FPS and CPU/GPU timing summaries even with replay off.
Reports never attach replay files.

On the beta server, choose **Send report** in briefing or the **Esc** menu.
After a crash, rejoin and select the interrupted session. Logs and current
game settings start checked. System information, hardware information and
the dump require your choice every time. Dumps may contain private information.
**Preview report** shows the text files and the size of any selected dump.
**Send** queues the report for the displayed server for up to 14 days.
The separate automatic network error option starts off and sends only recent
diagnostic events and basic report details. The server normally retains
reports for 30 days.

Asset and dataset credits are in `credits/assets/README.txt`; bundled software
licenses are in `licenses/`. For the town: map data © OpenStreetMap contributors,
ODbL 1.0, https://www.openstreetmap.org/copyright. Imagery and elevation use
Copernicus Sentinel-2 and Copernicus DEM GLO-30. The town asset pack adds
`credits/assets/MAP.txt` with the selected acquisition year and map fingerprint.
`credits/assets/VEGETATION.txt` separately identifies the selected forests and
trees, including their reference imagery. `credits/software/` lists runtime
and preparation software; client `licenses/` includes bundled JSON/stb and
Detour notices, together with platform dependency notices.
Keep these notices with any redistributed package.
Portions of this software are copyright © 2024 The FreeType Project
(www.freetype.org). All rights reserved.

Download `godollo-client-linux-x86_64` from the **Build apps** workflow and
extract the enclosed tarball. It targets Ubuntu 24.04 x86-64 (glibc 2.39) and
compatible newer desktop Linux systems, with X11/XWayland and an OpenGL 3.3
graphics driver. Older glibc versions and 32-bit systems are not supported.
On Ubuntu, the desktop runtime packages can be installed with:

```sh
sudo apt install libopengl0 libgl1 libstdc++6 libx11-6 libxrandr2 libxinerama1 libxcursor1 libxi6
```

Start with the launcher so the included libraries are found:

```sh
./run-client.sh assets/test.glb --no-trees --zombie-count 0
```

Choose Single Player, Host Game or Join Game from the menu. Single Player and
Host Game include an embedded server; no separate server installation is needed.
Escape leaves a session and returns to the menu. Edit the UDP host port or numeric
join address in the menu. Direct startup is also available with `--single-player`,
`--host [--port 27020]`, or `--connect SERVER_IP:27020`. Hosting uses direct UDP;
firewall rules and router port forwarding remain manual. Remote peers must use
the same scene and options. The executable/launcher retain their existing client
names for compatibility. The package contains the game,
shaders, first-person weapon models and their attribution, the Set grip hand
and its CC0 provenance in `assets/crafting/grip_hand/`,
weapon/inventory configuration, forest configuration, a small sample
scene, and third-party library notices. It includes the client libraries found
at build time, except glibc, the C++ runtime, and the OpenGL dispatch/driver stack; those come from
the destination system. A desktop X11/XWayland installation is also required.
The launcher resolves relative map paths from the package folder.

Characters are saved in `userdata/characters/current/` beside `godollo_client`;
retired characters stay in `userdata/characters/retired/`. Set
`GD_CHARACTER_PROFILE` to another `character.json` path to override the save base.
See the [Characters guide](../README.md#characters) for carrying over older saves.

**F12 → Graphics** switches between Windowed, Maximized (default) and
Fullscreen. Press **Tab** to release or capture the mouse. Switching back to
the game restores that choice. Minimizing stops drawing while the world keeps
running. Use `--fullscreen`
to cover the monitor without a title bar, `--maximized` to keep the title bar
or `--windowed` for a resizable window. `--resolution` selects `960x540`,
`1280x720` (default) or `1920x1080` for the 3D scene. The HUD stays sharp at
the window's native resolution.

OpenGL selection is automatic at startup. The client uses the 4.3 target
when the driver provides OpenGL 4.3 and GLSL 4.30 or newer, otherwise 3.3.
Use `--opengl-version 3.3` for the baseline shaders or `--opengl-version 4.3`
to request a 4.3 context with a 3.3 fallback.

The RmlUi HUD and Modern menu use bundled IBM Plex Sans for content, Plex Sans
Condensed Medium for headings, and Plex Mono for numeric readouts. No system
font installation is needed. Set `GD_HUD_FONT` to a `.ttf` path to override the
content font. Classic retains the project's pixel font. Font attribution is
in `credits/assets/FONTS.txt`; the SIL Open Font License 1.1 is included in
`credits/assets/IBM_PLEX_OFL.txt` and `licenses/IBM-Plex.txt`.

For the actual town, extract a matching `godollo-assets.zip` into this folder
after extracting the client into a fresh folder. The host can create it with
`tools/package_multiplayer_assets.py` from a prepared source checkout. Then run:

```sh
./run-client.sh output/godollo.glb
```

For a performance comparison without cars, add `--no-cars`. With Single Player,
`./play-town.sh --single-player --no-cars` disables them on the embedded server
and client; separate servers and clients must all use the same setting.

The content ZIP also supplies `play-town.sh`: use `./play-town.sh` (or
`sh play-town.sh`) to open the town menu with that pack's exact map, vegetation
and disabled-layer options. It accepts extra arguments such as `--single-player`
or `--host`. Use the server's spawn, zombie-count/radius, and vegetation options. The CI build
does not generate or bundle the large town, tree, or zombie assets. Gameplay
retains the multiplayer prototype's current limitations. Gameplay audio and
wind ambience use OpenAL; use `--no-audio` to mute. Audio needs matching
protocol-23 clients and servers.

To package a local Linux build, run `cmake -P multiplayer/linux/package.cmake`.
Set `-DBUILD_DIR=/path/to/build` before `-P` for another build directory.
The packager uses Debian/Ubuntu copyright files for bundled system libraries.
For a custom static Protobuf build, also provide `-DPROTOBUF_LICENSE=/path/to/LICENSE`.
