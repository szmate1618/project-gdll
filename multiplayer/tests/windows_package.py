"""Check the extracted Windows game from outside its package and checkout."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

from vehicle_package import check_vehicle_package


def check_contents(package):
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
    required = [
        "godollo_client.exe", "OpenAL32.dll", "run-game.cmd", "README.md",
        "GodolloCrashReporter.exe", "licenses/crashpad-notices.txt", "ui/report.rml", "ui/report.rcss",
        "storage/equipment.toml", "storage/backpacks.toml", "storage/loadout.toml",
        "assets/test.glb", "assets/test.navmesh", "inventory.toml", "doors.toml", "skills.toml", "skills/melee/punch.skill.toml",
        "skills/melee/kick.skill.toml",
        "assets/player/locomotion.json", "assets/player/seats.json", "assets/pigeon/flock.json",
        "credits/assets/PIGEONS.txt", "credits/assets/UNDEAD_DOGS.txt", "credits/assets/PLAYER.txt",
        "assets/terrain/Grass004_1K-JPG_Color.jpg", "credits/assets/TERRAIN_GRASS.txt",
        "assets/crafting/grip_hand.glb", "assets/crafting/grip_hand/README.md", "assets/crafting/grip_hand/LICENSE.txt",
        "shaders/basic.vert", "shaders/basic.frag", "shaders/sky.vert", "shaders/sky.frag",
        "shaders/laser_blade.vert", "shaders/laser_blade.frag",
        "shaders/sky_fog.glsl", "shaders/clouds.vert", "shaders/clouds.frag",
        "shaders/grip.vert", "shaders/grip.frag", "shaders/window.vert",
        "shaders/crop.vert", "shaders/scrub_depth.frag",
        "shaders/ambient_occlusion.vert", "shaders/ambient_occlusion.frag", "shaders/ambient_occlusion_apply.frag",
        "shaders/ambient_occlusion_depth.frag",
        "shaders/ground_field.vert", "shaders/ground_field.frag",
        "shaders/grass_tuft.vert", "shaders/surface_patterns.frag", "shaders/ground_edges.frag",
        "shaders/verge_roots.frag", "shaders/sun_depth.vert", "shaders/sun_depth.frag",
        "REPLAY.md", "shaders/replay_nv12.frag", "shaders/replay_hud.frag",
        "avformat-61.dll", "avcodec-61.dll", "avutil-59.dll",
        "licenses/FFmpeg-LGPL-2.1.txt", "licenses/OpenH264.txt", "licenses/nv-codec-headers.txt",
        "assets/audio/rustle.wav", "assets/audio/rustle2.wav", "assets/audio/rustle3.wav",
        "ui/main-menu.rml", "ui/main-menu.rcss", "ui/main-menu-classic.rcss", "ui/main-menu-modern.rcss",
        "ui/above-town.jpg", "ui/above-town.m1v", "licenses/pl_mpeg.txt",
        "assets/audio/rain.wav", "assets/audio/wind.wav", "assets/audio/thunder_distant.wav", "assets/audio/thunder_distant2.wav",
        "ui/fonts/menu-pixel.ttf", "ui/character-editor.rcss", "ui/character-clothes.rcss", "ui/host-game.rcss",
        "ui/fonts/plex/IBMPlexSans-Regular.ttf", "ui/fonts/plex/IBMPlexSansCondensed-Medium.ttf",
        "ui/fonts/plex/IBMPlexMono-Regular.ttf", "licenses/IBM-Plex.txt",
        "credits/assets/FONTS.txt", "credits/assets/IBM_PLEX_OFL.txt",
        "ui/hud.rml", "ui/hud.rcss", "ui/command-wheel.rcss", "ui/palette.rcss", "ui/hud-icons.rcss", "ui/hud.vert", "ui/hud.frag", "licenses/RmlUi.txt",
        "ui/hud-backdrop.vert", "ui/hud-backdrop.frag", "ui/hud-backdrop-update.vert", "ui/hud-backdrop-update.frag",
        "gui/hud-icons.json", "data/assets/game-icons/hud/health.png", "data/assets/game-icons/hud/pistol.png",
        "data/assets/game-icons/license.txt", "credits/assets/HUD_ICONS.txt",
        "gui/character-faces.json", "credits/assets/CHARACTER_FACES.txt",
        "multiplayer/client/character_creation.vert", "multiplayer/client/character_creation.frag",
        "ui/inventory.rml", "ui/skills.rml", "ui/skills.rcss", "ui/health.rml", "ui/health-body.png",
        "ui/map.rml", "ui/settings.rml", "ui/settings.rcss", "ui/loadout.rml", "ui/loadout.rcss",
        "multiplayer/client/players.vert", "multiplayer/client/players.frag",
        "multiplayer/client/character_fabric.glsl", "data/assets/game-icons/hud/dead-head.png",
        "credits/assets/README.txt", "licenses/GameNetworkingSockets.txt",
        "licenses/zstd.txt", "licenses/KTX-Software/LICENSE.md", "licenses/KTX-Software/LICENSES/Apache-2.0.txt",
    ]
    for name in required:
        if not (package / name).is_file():
            raise RuntimeError("Package is missing " + name)
    if any(path.suffix.lower() in {".fbx", ".gdp", ".gdr", ".key"} for path in package.rglob("*")):
        raise RuntimeError("Loose player model or development key in the standard package")
    license = (package / "credits/assets/IBM_PLEX_OFL.txt").read_bytes()
    if b"SIL OPEN FONT LICENSE Version 1.1" not in license or license != (package / "licenses/IBM-Plex.txt").read_bytes():
        raise RuntimeError("Packaged IBM Plex license must match the original notice")
    if "IBM Plex" not in (package / "credits/assets/FONTS.txt").read_text(encoding="utf-8"):
        raise RuntimeError("Package is missing IBM Plex attribution")
    faces = json.loads((package / "gui/character-faces.json").read_text())["icons"]
    if len(faces) != 20:
        raise RuntimeError("Character creation requires the 20 selected face stamps")
    editor = (package / "ui/main-menu.rml").read_text(encoding="utf-8")
    for name in ("briefing", "mission-menu", "report"):
        page = (package / "ui" / (name + ".rml")).read_text(encoding="utf-8")
        for control in {"briefing": ("briefing-report",),
                        "mission-menu": ("mission-report", "mission-save-exit", "mission-question", "mission-description"),
                        "report": ("logs", "settings", "system", "hardware", "dump", "auto", "preview", "send")}[name]:
            if f'id="{control}"' not in page:
                raise RuntimeError("Missing packaged UI control " + control)
    if 'id="hosting-rejoin"' not in editor:
        raise RuntimeError("Packaged hosting menu is missing the rejoin control")
    for control in ("open-settings", "privacy-tab", "generate-crash-dumps", "settings-back"):
        if f'id="{control}"' not in editor:
            raise RuntimeError("Packaged privacy settings are missing " + control)
    for control in ("character-view", "painting-tab", "clothes-tab", "clothes-types", "clothes-list", "clothes-color"):
        if f'id="{control}"' not in editor:
            raise RuntimeError("Packaged character editor is missing " + control)
    for name in faces:
        if not (package / "data/assets/game-icons/character-faces" / (name + ".png")).is_file():
            raise RuntimeError("Package is missing character face " + name)
    check_vehicle_package(package)
    for name in ("pistol", "submachine_gun", "shotgun", "sniper", "he_grenade", "molotov"):
        for suffix in ("inventory.toml", "gameplay.toml", "acoustics.toml", "tags.txt"):
            filename = f"storage/weapons/{name}.{suffix}"
            if not (package / filename).is_file():
                raise RuntimeError("Package is missing " + filename)
        model = package / "assets/weapons" / (name + ".glb")
        if not model.is_file() or model.read_bytes()[:4] != b"glTF":
            raise RuntimeError("Package is missing a generated weapon model: " + name)
    if not (package / "assets/audio/sources.json").is_file():
        raise RuntimeError("Package is missing audio resources")
    if (package / "assets/crafting/grip_hand.glb").read_bytes()[:4] != b"glTF":
        raise RuntimeError("Package Set grip hand must be a generated GLB")
    for suffix in ("inventory.toml", "acoustics.toml", "tags.txt"):
        filename = f"storage/medical/bandage.{suffix}"
        if not (package / filename).is_file():
            raise RuntimeError("Package is missing " + filename)
    for name in ("pistol_rounds", "smg_rounds", "sniper_rounds", "shotgun_shells", "he_grenades", "molotovs"):
        for suffix in ("inventory.toml", "acoustics.toml", "tags.txt"):
            filename = f"storage/ammo/{name}.{suffix}"
            if not (package / filename).is_file():
                raise RuntimeError("Package is missing " + filename)


def check_accented_install(package):
    # Keep the map argument ASCII. The client must find the weapon GLBs
    # through its own executable directory, including all the accents.
    installed = package.rename(package.with_name("Gödöllő game files"))
    result = subprocess.run([installed / "godollo_client.exe", "assets/test.glb", "--single-player",
                             "--headless", "--no-trees", "--zombie-count", "0", "--seconds", "1"],
                            cwd=installed, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=20)
    if result.returncode or b"Spawned as player 1" not in result.stdout:
        raise RuntimeError("Could not spawn from the accented installation path:\n" +
                           result.stdout.decode(errors="replace"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server", type=Path)
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    server = args.server.resolve()
    checks = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory(prefix="godollo Windows package ") as tmp:
        destination = Path(tmp)
        package = destination / "game files"
        with zipfile.ZipFile(args.archive) as archive:
            archive.extractall(package)
        check_contents(package)
        client = package / "godollo_client.exe"
        asset = package / "assets/test.glb"
        subprocess.run([client, "--help"], cwd=destination, check=True, timeout=15)
        # Includes private admission, embedded hosting, joining,
        # orderly shutdown and abrupt host loss using the actual packaged game.
        subprocess.run([sys.executable, checks / "game_modes.py", client, asset],
                       cwd=destination, check=True, timeout=45)
        # Check compatibility with the separately built dedicated server,
        # including content fingerprints, movement and packet loss.
        subprocess.run([sys.executable, checks / "loopback.py", server, client, asset],
                       cwd=destination, check=True, timeout=45)
        if os.name == "nt":
            from zstandard import ZstdCompressor
            packed = asset.with_suffix(".glb.zst")
            packed.write_bytes(ZstdCompressor(level=3, write_checksum=True).compress(asset.read_bytes()))
            # CALL handles a batch path containing spaces after cmd /c. The
            # scene is intentionally relative to the launcher, not this cwd.
            subprocess.run([os.environ.get("COMSPEC", "cmd.exe"), "/d", "/c", "call",
                            package / "run-game.cmd", "assets/test.glb.zst", "--single-player",
                            "--headless", "--no-trees", "--zombie-count", "0", "--seconds", "1"],
                           cwd=destination, check=True, timeout=20)
        check_accented_install(package)
        print("Relocated Windows game package and session checks passed")


if __name__ == "__main__":
    main()
