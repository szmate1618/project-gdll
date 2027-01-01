# Windows game application

[Experimental instant replay](REPLAY.md) uses the bundled FFmpeg libraries.
Press **F11** to save up to 60 seconds of clean gameplay and compressed
HUD data for future compositing. **Shift+F11** saves a single video with
the HUD and reticle baked in. **F6** toggles recording. Clips are silent
and stored in `userdata/replays/` beside the executable.
Each clip includes a local `performance.csv` with frame times matched to
the video.

During the private beta, **GodolloCrashReporter.exe** starts with the game to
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

This x64 game is built by the repository's **Build apps** GitHub workflow.
It requires a graphics driver supporting OpenGL 3.3 and the Microsoft Visual C++
2015–2022 x64 Redistributable:
https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist

Extract the complete ZIP and double-click **`run-game.cmd`**. The launcher sets
its working directory to the package folder and opens the game menu. It looks
for `output/godollo.glb.gdmap` first, then `output/godollo.glb.zst` or
`output/godollo.glb` for older packs.
Otherwise it selects the included sample scene with trees and zombies disabled.
The same content ZIP works on Linux and Windows. The game reads Zstandard
and KTX2 directly and uses the original vegetation images if the graphics
driver lacks S3TC. Players need no separate encoder or Python installation.
Keep the resources, `OpenAL32.dll`, `avcodec-61.dll`, `avformat-61.dll`
and `avutil-59.dll` beside `godollo_client.exe`. The executable and artifact names
retain "client" for compatibility; this is the full game, including its server.

Characters are saved in `userdata\characters\current\` beside `godollo_client.exe`;
retired characters stay in `userdata\characters\retired\`. Set
`GD_CHARACTER_PROFILE` to another `character.json` path to override the save base.
See the [Characters guide](../README.md#characters) for carrying over older saves.

- **Single Player** starts a private, one-player loopback server automatically.
  It works without internet or an online service.
- **Host Game** starts the same authoritative server for up to eight total
  players, including the host. Set the UDP port in the menu (27020 by default).
  Other players join your numeric IP and port. Firewall permission and router
  port forwarding, where needed, are still manual.
- **Join Game** connects to the numeric IP and port in the menu without starting
  a local server. It can join integrated hosts or the standalone server.

Escape leaves a session and returns to the menu. Closing the window also stops
an embedded server; connection failures return to the menu for retry. No separate
server program needs to be installed or managed for Single Player or Host Game.

To start a mode directly, open PowerShell in the extracted folder:

```powershell
.\run-game.cmd assets/test.glb --single-player --no-trees --zombie-count 0
.\run-game.cmd assets/test.glb --host --port 27020 --no-trees --zombie-count 0
.\run-game.cmd assets/test.glb --connect SERVER_IP:27020 --no-trees --zombie-count 0
```

Arguments to the launcher are passed to `godollo_client.exe`; relative scene
paths are resolved from the package folder even when the launcher is invoked
from another working directory.

For the actual town, extract a matching asset ZIP created from the prepared
source checkout with `tools/package_multiplayer_assets.py` into a fresh game
folder. Preserve its `output/`, `assets/`, and `storage/` directories and matching
configuration files. The asset ZIP contains the map, companion layers, trees,
forest textures, and zombie models; it is shared with Linux and contains no
executables. The workflow does not download or generate those large assets.
After installing that content ZIP, use its **`play-town.cmd`** launcher to open
the town menu with the exact map and vegetation options selected by the packager.
This also supports packs made with custom map names or disabled layers. The
base `run-game.cmd` remains available for the sample scene or explicit arguments.
For joining, use the host's spawn, zombie-count/radius, and vegetation options.

Shaders (including the menu and player shaders), first-person weapon models
with attribution, the Set grip hand with CC0 provenance in
`assets/crafting/grip_hand/`, weapon definitions, inventory, vehicles, and audio
are included. GLEW, OpenSSL, Protobuf and GameNetworkingSockets are linked into
the game; the Microsoft runtime is supplied by the Redistributable. The included
OpenAL DLL supplies audio (`--no-audio` to mute). Existing multiplayer gameplay
and audio limitations are documented in `multiplayer/README.md` in the source
repository.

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

The RmlUi gameplay HUD uses bundled Game-icons.net icons; see
`credits/assets/HUD_ICONS.txt`. Menus retain their artwork placeholders.
The HUD and Modern menu use bundled IBM Plex Sans for content, Plex Sans
Condensed Medium for headings, and Plex Mono for numeric readouts. Set
`GD_HUD_FONT` to a `.ttf` path to override the content font. Classic retains
the project's pixel font. Font attribution is in `credits/assets/FONTS.txt`;
the SIL Open Font License 1.1 is included in `credits/assets/IBM_PLEX_OFL.txt`
and `licenses/IBM-Plex.txt`.

The workflow builds the game, dedicated server and headless session checks. It
checks the cross-platform scene fingerprint, private single-player admission,
eight-player capacity, integrated hosting, joining, disconnects and dedicated
server compatibility. After packaging, it extracts the ZIP outside the checkout
and runs the packaged game's headless modes and launcher from another working
directory, including paths containing spaces. Interactive OpenGL rendering and
Linux-server/Windows-client gameplay still need Windows hardware validation.

## Dependency choices

`vcpkg.json` pins the package registry and Protobuf 3.21.12 to match the older
GameNetworkingSockets 1.4.1 build used on Linux. Both host and target use
`x64-windows-static-md`: static third-party libraries with the dynamic Microsoft
runtime. The build uses MSVC 2022 and CMake 3.31. Building KTX-Software
uses Bash from Git for Windows. Zstandard comes from vcpkg.
CMake copies the OpenAL and [replay](REPLAY.md) DLLs beside the executable.
The Windows workflow builds the replay libraries with MinGW-w64 before
configuring the MSVC game. Linux CI continues to run the full regression suites, including the
X11 game-menu test.
