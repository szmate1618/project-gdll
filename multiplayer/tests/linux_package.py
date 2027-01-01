"""Check a relocated Linux client package using real networking and optional graphics."""
import argparse
import csv
import hashlib
import json
import os
import shutil
from pathlib import Path
import socket
import subprocess
import sys
import tarfile
import tempfile
import time
import wave

from zombie_loopback import write_glb

from inventory_package import check_inventory_package
from vehicle_package import check_vehicle_package


def check_credits(package):
    """Credits must survive relocation without referring back to the checkout."""
    if not os.access(package / "GodolloCrashReporter", os.X_OK) or not (package / "licenses/crashpad-notices.txt").is_file():
        raise RuntimeError("Missing executable crash handler or notices")
    for texture in ("Grass004_1K-JPG_Color.jpg", "grass_views.png", "grass_overhead.png"):
        if not (package / "assets/terrain" / texture).is_file():
            raise RuntimeError("Package is missing terrain grass detail: " + texture)
    for document, controls in {
        "briefing": ("briefing-reset", "briefing-recall", "briefing-return", "briefing-pool", "briefing-random",
                     "failure-debriefing", "briefing-report"),
        "mission-menu": ("mission-title", "mission-debriefing", "mission-copy", "mission-resume", "mission-abandon",
                         "mission-save-exit", "mission-question", "mission-description", "mission-report"),
        "report": ("logs", "settings", "system", "hardware", "dump", "auto", "preview", "send"),
        "main-menu": ("character-random", "character-use", "hosting-rejoin", "open-settings",
                      "privacy-tab", "generate-crash-dumps", "settings-back"),
    }.items():
        page = (package / "ui" / (document + ".rml")).read_text(encoding="utf-8")
        if not (package / "ui" / (document + ".rcss")).is_file() or any(
                f'id="{control}"' not in page for control in controls):
            raise RuntimeError(f"Missing packaged UI in {document}")
    if not (package / "scenarios/campaign/mariabesnyo/scenario.toml").is_file():
        raise RuntimeError("Missing packaged campaign configuration")
    previews = Path(__file__).resolve().parents[2] / "storage/previews"
    for image in previews.glob("*.png"):
        installed = package / "storage/previews" / image.name
        if not installed.is_file() or installed.read_bytes() != image.read_bytes():
            raise RuntimeError(f"Missing or changed catalog preview {image.name}")
    for color in ("red", "yellow", "blue", "white", "black", "beige"):
        for kind in ("inventory", "acoustics"):
            if not (package / "storage/items" / f"spray_{color}.{kind}.toml").is_file():
                raise RuntimeError(f"Missing {color} spray paint {kind} definition")
    for shader in ("basic.vert", "basic.frag"):
        if "SPRAY_PAINT" not in (package / "shaders" / shader).read_text(encoding="utf-8"):
            raise RuntimeError(f"Missing spray paint support in {shader}")
    basic = (package / "shaders/basic.frag").read_text(encoding="utf-8")
    if "vBrush.x < 0." not in basic:
        raise RuntimeError("Missing building bullet decal shader")
    if any(name not in basic for name in ("uCanopyMap", "uCanopyHeight", "uMoonFoliage")):
        raise RuntimeError("Missing height-aware canopy or moonlight shading")
    map_ui = (package / "ui/map.rml").read_text(encoding="utf-8")
    for layer in ("satellite", "forest", "vegetation", "water", "fences"):
        if f'id="layer-{layer}"' not in map_ui:
            raise RuntimeError(f"Missing packaged map layer control for {layer}")
    settings = (package / "ui/settings.rml").read_text(encoding="utf-8")
    if "graphics-opengl" in settings:
        raise RuntimeError("Startup-only OpenGL controls in the in-game menu")
    for control in ("windowed", "maximized", "fullscreen"):
        if f'id="graphics-{control}"' not in settings:
            raise RuntimeError(f"Missing packaged display control for {control}")
    if 'id="graphics-cosmetic" type="range"' not in settings:
        raise RuntimeError("Missing packaged cosmetic detail slider")
    if 'id="graphics-ao" type="range"' not in settings:
        raise RuntimeError("Missing packaged ambient occlusion slider")
    if 'id="graphics-remote-headlights" type="range"' not in settings:
        raise RuntimeError("Missing packaged headlight range slider")
    for size in (1024, 2048, 3072):
        if f'id="graphics-sun-{size}"' not in settings:
            raise RuntimeError(f"Missing packaged sun shadow resolution control for {size}")
    expected = {
        "README.txt": "ASSET AND DATA CREDITS",
        "OPENSTREETMAP.txt": "© OpenStreetMap contributors",
        "SENTINEL.txt": "Contains modified Copernicus Sentinel data",
        "COPERNICUS_DEM.txt": "do not incur any liability",
        "WEAPONS.txt": "chilly_durango",
        "PLAYER.txt": "Low Poly Human",
        "ZOMBIES.txt": "Denys Almaral",
        "UNDEAD_DOGS.txt": "Lowbit Lab",
        "AUDIO.txt": "Michel Baradari",
        "HUD_ICONS.txt": "Game-icons.net",
        "CHARACTER_FACES.txt": "Game-icons.net",
        "FONTS.txt": "IBM Plex",
        "TERRAIN_GRASS.txt": "Lennart Demes / ambientCG",
        "IBM_PLEX_OFL.txt": "SIL OPEN FONT LICENSE Version 1.1",
    }
    for name in ("hud.rml", "hud.rcss", "command-wheel.rcss", "palette.rcss", "hud-icons.rcss", "hud.vert", "hud.frag",
                 "inventory.rml", "skills.rml", "skills.rcss", "health.rml", "health-body.png", "map.rml",
                 "settings.rml", "settings.rcss", "loadout.rml", "loadout.rcss"):
        if not (package / "ui" / name).is_file():
            raise RuntimeError("Package is missing HUD resource " + name)
    for name in ("hud-backdrop.vert", "hud-backdrop.frag", "hud-backdrop-update.vert", "hud-backdrop-update.frag"):
        if not (package / "ui" / name).is_file():
            raise RuntimeError("Package is missing adaptive HUD resource " + name)
    for name in ("main-menu.rml", "main-menu.rcss", "main-menu-classic.rcss", "main-menu-modern.rcss",
                 "above-town.jpg", "above-town.m1v", "fonts/menu-pixel.ttf", "character-editor.rcss", "character-clothes.rcss", "host-game.rcss"):
        if not (package / "ui" / name).is_file():
            raise RuntimeError("Package is missing main menu resource " + name)
    if "Dominic Szablewski" not in (package / "licenses/pl_mpeg.txt").read_text(encoding="utf-8"):
        raise RuntimeError("Missing PL_MPEG attribution")
    if "Zstandard" not in (package / "licenses/zstd.txt").read_text(encoding="utf-8"):
        raise RuntimeError("Missing Zstandard attribution")
    for name in ("rain.wav", "wind.wav", "thunder_distant.wav", "thunder_distant2.wav"):
        if not (package / "assets/audio" / name).is_file():
            raise RuntimeError("Package is missing title ambience " + name)
    for name in ("rain.wav", "wind.wav"):
        with wave.open(str(package / "assets/audio" / name), "rb") as track:
            size = track.getnframes() * track.getnchannels() * track.getsampwidth()
            if not 0 < size <= 3 * 1024 * 1024:
                raise RuntimeError(f"Packaged {name} must fit the OpenAL ambience loop budget")
    for name in ("IBMPlexSans-Regular.ttf", "IBMPlexSansCondensed-Medium.ttf", "IBMPlexMono-Regular.ttf"):
        if not (package / "ui/fonts/plex" / name).is_file():
            raise RuntimeError("Package is missing bundled UI font " + name)
    if (package / "licenses/IBM-Plex.txt").read_bytes() != (package / "credits/assets/IBM_PLEX_OFL.txt").read_bytes():
        raise RuntimeError("Packaged IBM Plex license must match the original notice")
    icons = json.loads((package / "gui/hud-icons.json").read_text())["icons"]
    for name in icons:
        if not (package / "data/assets/game-icons/hud" / (name + ".png")).is_file():
            raise RuntimeError("Package is missing HUD icon " + name)
    faces = json.loads((package / "gui/character-faces.json").read_text())["icons"]
    if len(faces) != 20:
        raise RuntimeError("Character creation requires the 20 selected face stamps")
    for name in faces:
        if not (package / "data/assets/game-icons/character-faces" / (name + ".png")).is_file():
            raise RuntimeError("Package is missing character face " + name)
    if "dead-head" not in icons:
        raise RuntimeError("Missing fallen operator icon")
    for name in ("character_creation.vert", "character_creation.frag", "character_fabric.glsl"):
        if not (package / "multiplayer/client" / name).is_file():
            raise RuntimeError("Package is missing character preview shader " + name)
    editor = (package / "ui/main-menu.rml").read_text(encoding="utf-8")
    for control in ("character-view", "painting-tab", "clothes-tab", "clothes-types", "clothes-list", "clothes-color"):
        if f'id="{control}"' not in editor:
            raise RuntimeError("Packaged character editor is missing " + control)
    for name in ("equipment.toml", "backpacks.toml", "loadout.toml"):
        if not (package / "storage" / name).is_file():
            raise RuntimeError("Package is missing storage resource " + name)
    for name in ("doors.toml", "skills.toml", "skills/melee/punch.skill.toml", "skills/melee/kick.skill.toml"):
        if not (package / name).is_file():
            raise RuntimeError("Package is missing skill resource " + name)
    check_inventory_package(package)
    for name, credit in expected.items():
        path = package / "credits/assets" / name
        if credit not in path.read_text(encoding="utf-8"):
            raise RuntimeError("Missing asset credit in " + str(path))
    if "credits/assets/README.txt" not in (package / "README.md").read_text(encoding="utf-8"):
        raise RuntimeError("Package README must point to asset credits")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server", type=Path)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--graphics", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="godollo Linux package ") as tmp:
        destination = Path(tmp)
        with tarfile.open(args.archive) as archive:
            archive.extractall(destination, filter="data")
        package = destination / "godollo-client-linux-x86_64"
        check_credits(package)
        check_vehicle_package(package)
        audio = package / "assets/audio"
        manifest = json.loads((audio / "sources.json").read_text())
        for name in ("rustle.wav", "rustle2.wav", "rustle3.wav", "dry_rustle.wav", "dry_rustle2.wav", "twig_snap.wav"):
            entry = next(asset for asset in manifest["assets"] if asset["file"] == name)
            if hashlib.sha256((audio / name).read_bytes()).hexdigest() != entry["sha256"]:
                raise RuntimeError("Packaged undergrowth recording differs from its provenance: " + name)
        if not list((package / "lib").glob("libopenal.so*")):
            raise RuntimeError("Package lacks the shared OpenAL audio library")
        for notice in ("FFmpeg-LGPL-2.1.txt", "OpenH264.txt", "nv-codec-headers.txt"):
            if not (package / "licenses" / notice).is_file():
                raise RuntimeError("Missing replay library notice " + notice)
        bindings = subprocess.check_output(["ldd", package / "godollo_client"], text=True,
                                           env=dict(os.environ, LD_LIBRARY_PATH=str(package / "lib")))
        for name in ("libavformat.so.61", "libavcodec.so.61", "libavutil.so.59"):
            if str(package / "lib" / name) not in bindings:
                raise RuntimeError("Client did not load the packaged library " + name)
        for name in ("pistol", "submachine_gun", "sniper", "shotgun", "he_grenade", "molotov"):
            model = package / "assets/weapons" / (name + ".glb")
            if not model.is_file() or model.read_bytes()[:4] != b"glTF":
                raise RuntimeError("Package is missing a generated weapon model: " + str(model))
        if not (package / "assets/weapons/README.md").is_file():
            raise RuntimeError("Package is missing weapon attribution")
        grip = package / "assets/crafting/grip_hand.glb"
        if not grip.is_file() or grip.read_bytes()[:4] != b"glTF":
            raise RuntimeError("Package is missing the Set grip hand model")
        for name in ("README.md", "LICENSE.txt"):
            if not (package / "assets/crafting/grip_hand" / name).is_file():
                raise RuntimeError("Package is missing the Set grip hand provenance: " + name)
        if not (package / "REPLAY.md").is_file():
            raise RuntimeError("Package is missing the replay instructions")
        for name in ("basic.vert", "basic.frag", "sky.vert", "sky.frag", "sky_fog.glsl",
                     "laser_blade.vert", "laser_blade.frag",
                     "clouds.vert", "clouds.frag",
                     "grip.vert", "grip.frag", "crop.vert", "scrub_depth.frag", "window.vert",
                     "ambient_occlusion.vert", "ambient_occlusion.frag", "ambient_occlusion_apply.frag",
                     "ambient_occlusion_depth.frag",
                     "ground_field.vert", "ground_field.frag",
                     "surface_patterns.frag", "ground_edges.frag", "sun_depth.vert", "sun_depth.frag",
                     "replay_nv12.frag", "replay_hud.frag"):
            if not (package / "shaders" / name).is_file():
                raise RuntimeError("Package is missing a shader: " + name)
        if not (package / "assets/pigeon/flock.json").is_file():
            raise RuntimeError("Package is missing the animated pigeon meshes")
        for name in ("locomotion.json", "seats.json"):
            if not (package / "assets/player" / name).is_file():
                raise RuntimeError("Package is missing player motion data " + name)
        if any(path.suffix.lower() in {".fbx", ".gdp", ".gdr", ".key"} for path in package.rglob("*")):
            raise RuntimeError("Loose player model or development key in the standard package")
        client, asset = package / "run-client.sh", package / "assets/test.glb"
        environment = dict(os.environ)
        environment.pop("LD_LIBRARY_PATH", None)
        environment.pop("GD_PLAYER_RIG_KEY", None)
        subprocess.run([client, "--help"], cwd=destination, env=environment, check=True, capture_output=True)
        subprocess.run([sys.executable, Path(__file__).resolve().with_name("loopback.py"), args.server.resolve(), client, asset],
                       cwd=destination, env=environment, check=True)
        # The packaged checker level above is too small for zombie placement.
        # Use the network fixtures to test playback in the installed client.
        ground, character = destination / "ground.glb", destination / "test-zombie.glb"
        write_glb(ground, False)
        write_glb(character, True)
        zombies = ["--zombies", str(character), "--zombie-count", "1", "--zombie-radius", "32"]
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        log = destination / "server.log"
        with log.open("w") as output:
            server = subprocess.Popen([args.server.resolve(), ground, "--no-trees", *zombies,
                                       "--no-zombie-perception", "--port", str(port)],
                                      stdout=output, stderr=subprocess.STDOUT, env=environment)
            try:
                deadline = time.monotonic() + 10
                while "Listening on UDP" not in log.read_text():
                    if server.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError("Server startup failed:\n" + log.read_text())
                    time.sleep(.05)
                common = [str(ground), "--connect", f"127.0.0.1:{port}", "--no-trees", *zombies]
                playback = subprocess.run([client, *common, "--headless", "--no-audio", "--seconds", "2"],
                                          cwd=destination, capture_output=True, text=True, timeout=15, env=environment)
                if playback.returncode or "zombies=1" not in playback.stdout.split():
                    raise RuntimeError("Packaged client lost the replicated zombie:\n" + playback.stdout + playback.stderr)
                for resource in ("inventory.toml", "assets/player/locomotion.json"):
                    path = package / resource
                    original = path.read_bytes()
                    # Preserve valid syntax while changing the handshake fingerprint.
                    path.write_bytes(original + b"\n")
                    try:
                        rejected = subprocess.run([client, *common, "--headless", "--seconds", "2"], cwd=destination,
                                                  capture_output=True, text=True, timeout=10, env=environment)
                        if rejected.returncode == 0 or "Content mismatch" not in rejected.stdout + rejected.stderr:
                            raise RuntimeError(f"Client ignored its packaged {resource} or failed unexpectedly:\n" +
                                               rejected.stdout + rejected.stderr)
                    finally:
                        path.write_bytes(original)
                if args.graphics:
                    screenshot = destination / "frame.ppm"
                    # Exercise all three Balanced AO passes from the relocated package.
                    preferences = package / "userdata/settings.toml"
                    preferences.parent.mkdir(exist_ok=True)
                    preferences.write_text(
                        'schema_version = 2\n[graphics]\nwindow_mode = "fullscreen"\nopengl_version = "4.3"\n'
                        'render_resolution = "1280x720"\n'
                        'distant_scenery_meters = 0\nshadow_casters = "objects"\nskip_highest_detail = false\n'
                        'ambient_occlusion_quality = "balanced"\nremote_headlight_range_meters = 10\n'
                        '[audio]\nvolume = 0.6\n', encoding="utf-8")
                    # The complete outfit must be available from the installed
                    # binary without Python, loose patterns or a local rig.
                    outfit = "fingerless,longsleeve,jeans,socks,balaclava,beret,kneepads,elbowpads"
                    # The shell launcher needs dirname. No FFmpeg executables
                    # are available to the game, even on developer machines.
                    commands = destination / "commands"
                    commands.mkdir()
                    (commands / "dirname").symlink_to(shutil.which("dirname"))
                    replay = ["--save-replay", "layers", "--replay-fps", "30"]
                    rendered = subprocess.run([client, *common, "--hidden", "--seconds", "1", "--screenshot", screenshot, *replay],
                                              cwd=destination, capture_output=True, text=True, timeout=30,
                                              env=dict(environment, GD_PLAYER_OUTFIT=outfit, PATH=str(commands)))
                    if (rendered.returncode or not screenshot.is_file() or "OpenGL renderer:" not in rendered.stdout
                            or "Settings: " in rendered.stderr):
                        raise RuntimeError("Packaged graphical client failed:\n" + rendered.stdout + rendered.stderr)
                    logs = list((package / "userdata/diagnostics/logs").glob("*.log"))
                    if len(logs) != 1 or "capture ready" not in logs[0].read_text() or "exit clean" not in logs[0].read_text():
                        raise RuntimeError("Relocated client failed to initialize local crash capture:\n" + rendered.stderr)
                    if (package / "userdata/diagnostics/pending").exists():
                        raise RuntimeError("A normal game session queued a report without consent")
                    fallback = "OpenGL 4.3 Core unavailable" in rendered.stderr and "OpenGL target: 3.3 Core" in rendered.stdout
                    if ("fullscreen; render resolution 1280x720" not in rendered.stdout or
                            ("OpenGL target: 4.3 Core" not in rendered.stdout and not fallback)):
                        raise RuntimeError("Packaged client ignored display preferences:\n" + rendered.stdout + rendered.stderr)
                    if "Using the standard player body" in rendered.stderr:
                        raise RuntimeError("Packaged player model failed to load:\n" + rendered.stderr)
                    if "Player outfit: " + outfit not in rendered.stderr:
                        raise RuntimeError("Packaged player outfit unavailable:\n" + rendered.stderr)
                    clips = list((package / "userdata/replays").glob("Replay-*"))
                    if len(clips) != 1 or clips[0].suffix == ".partial":
                        raise RuntimeError("Packaged replay failed:\n" + rendered.stdout + rendered.stderr)
                    with (clips[0] / "performance.csv").open(newline="") as stream:
                        timings = list(csv.DictReader(stream))
                    if not timings or int(timings[0]["video_frame"]) != 0 or not all(
                            float(row["frame_ms"]) > 0 and float(row["fps"]) > 0 and
                            float(row["cpu_render_ms"]) >= 0 and "gpu_ms" in row for row in timings):
                        raise RuntimeError("Missing or invalid packaged replay timings")
                    if " perf frames=" not in logs[0].read_text():
                        raise RuntimeError("Missing frame timing diagnostics")
                    for track in ("gameplay.mp4", "hud.mov"):
                        if not (clips[0] / track).stat().st_size:
                            raise RuntimeError("Empty replay file " + track)
                        if shutil.which("ffmpeg"):  # Independent decoder, outside the game.
                            subprocess.run(["ffmpeg", "-v", "error", "-xerror", "-i", clips[0] / track,
                                            "-f", "null", "-"], timeout=20, check=True)
                    portable = subprocess.run([client, *common, "--hidden", "--seconds", ".5", "--save-replay", "portable"],
                                              cwd=destination, capture_output=True, text=True, timeout=30,
                                              env=dict(environment, PATH=str(commands)))
                    archives = list((package / "userdata/replays").glob("Replay-*/hud.zst"))
                    if portable.returncode or len(archives) != 1 or archives[0].parent.suffix == ".partial":
                        raise RuntimeError("Packaged portable replay failed:\n" + portable.stdout + portable.stderr)
                    with archives[0].open("rb") as stream:
                        if stream.read(4) != b"\x28\xb5\x2f\xfd":
                            raise RuntimeError("Missing compressed HUD stream")
                    if not archives[0].with_name("gameplay.mp4").stat().st_size:
                        raise RuntimeError("Missing portable replay video")
                    # A broken relocated package must not silently load the
                    # development checkout's copy of a missing model.
                    for model in (package / "assets/weapons/pistol.glb", grip):
                        saved_model = model.with_suffix(".saved.glb")
                        model.rename(saved_model)
                        try:
                            broken = subprocess.run([client, *common, "--hidden", "--seconds", ".2"],
                                                    cwd=destination, capture_output=True, text=True, timeout=30, env=environment)
                            if broken.returncode == 0 or model.name not in broken.stdout + broken.stderr:
                                raise RuntimeError("Client ignored a missing packaged model:\n" + broken.stdout + broken.stderr)
                        finally:
                            saved_model.rename(model)
            finally:
                server.terminate()
                try:
                    server.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    server.kill()
                    server.wait()
        print("Relocated Linux client package checks passed")


if __name__ == "__main__":
    main()
