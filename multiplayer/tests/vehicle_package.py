"""Verify the vehicle data shipped in both desktop applications."""
import json
from pathlib import Path
import wave


def check_vehicle_package(package):
    with wave.open(str(package / "assets/audio/car_radio.wav"), "rb") as radio:
        if (radio.getsampwidth() != 2 or radio.getnchannels() != 1 or
                radio.getnframes() < 30 * radio.getframerate() or
                radio.getnframes() * 2 > 8 * 1024 * 1024 or
                len(radio.readframes(radio.getnframes())) != 2 * radio.getnframes()):
            raise RuntimeError("Missing or incomplete car radio broadcast")
    hud = (package / "ui/hud.rml").read_text(encoding="utf-8")
    if 'id="radio-station"' not in hud or 'id="radio-key">J<' not in hud:
        raise RuntimeError("Missing car radio display or incorrect toggle key")

    root = Path(__file__).resolve().parents[2]
    for name in ("horn_car.wav", "horn_ural.wav", "horn_kei.wav", "window_break.wav", "rain.wav"):
        relative = Path("assets/audio") / name
        if (package / relative).read_bytes() != (root / relative).read_bytes():
            raise RuntimeError(f"Incorrect packaged sound {name}")
    definitions = {path.stem: path for path in (root / "vehicles").glob("*.toml")}
    installed = {path.stem for path in (package / "vehicles").glob("*.toml")}
    if not definitions or installed != definitions.keys():
        raise RuntimeError(f"Packaged vehicle definitions differ: {sorted(installed ^ definitions.keys())}")

    # Check the per-car finish and the beam shared by surfaces and rain.
    for name in ("shaders/basic.vert", "shaders/basic.frag", "shaders/rain.frag", "shaders/headlight.glsl"):
        if (package / name).read_text(encoding="utf-8") != (root / name).read_text(encoding="utf-8"):
            raise RuntimeError(f"Packaged vehicle shader differs at {name}")

    seats = root / "assets/player/seats.json"
    for source in [seats, *definitions.values()]:
        name = source.relative_to(root)
        if (package / name).read_bytes() != source.read_bytes():
            raise RuntimeError(f"Packaged vehicle data differs at {name}")

    # A missing entry silently selects a generic driver pose in the client.
    fits = json.loads((package / "assets/player/seats.json").read_bytes())
    catalog = json.loads((root / "assets/vehicles/preparation.json").read_bytes())
    for variant in catalog["variants"]:
        name = variant["slug"].replace("-", "_")
        if name not in fits or name not in installed:
            raise RuntimeError(f"Missing packaged vehicle definition or seat fit for {name}")
