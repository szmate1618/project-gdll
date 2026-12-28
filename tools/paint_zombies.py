#!/usr/bin/env python3
"""Manually bake the stock zombies' colour tables and shared wear map."""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import sys
import tempfile

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from src.glb import read_glb
from src.map_publication import publish_files
from src.zombie_lod import numeric_attribute

ZOMBIES = ROOT / "assets/zombies"
# Row order and bind-space measurements are shared with src/zombie_paint.cpp.
REGIONS = ("head", "mouth", "chest", "torso", "arm", "hand", "thigh", "shin", "foot")
DYES = {
    "Female_A": (.525, .278, .215), "Female_B": (.40, .49, .53),
    "Female_C": (.47, .51, .37), "Female_D": (.40, .49, .53),
    "Female_E": (.682, .567, .414), "Male_A": (.375, .523, .58),
    "Male_B": (.64, .62, .51), "Male_C": (.40, .555, .603),
    "Male_D": (.30, .39, .39), "Male_E": (.50, .449, .345),
}


def mix(a, b, weight):
    return np.asarray(a) + (np.asarray(b) - a) * np.asarray(weight)[..., None]


def ramp(value, low, high):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def swatch_values(path):
    # Each 16px square is a separate paint sample. Filtering across a boundary
    # here would, for example, mix a shirt colour into the adjacent skin tone.
    rgb = np.asarray(Image.open(path).convert("RGB"), dtype=float) / 255
    cells = rgb.reshape(16, 16, 16, 16, 3).transpose(0, 2, 1, 3, 4)
    rgb = cells[:, :, 4:12, 4:12].mean(axis=(2, 3)).reshape(256, 3)
    linear = np.where(rgb <= .04045, rgb / 12.92, ((rgb + .055) / 1.055) ** 2.4)
    # Match the square-root working space of the colour study.
    return np.sqrt(linear) @ [.2126, .7152, .0722]


def grade(name, region, value):
    """Keep authored light/dark folds while separating reused skin and cloth IDs."""
    swatch = np.arange(256)
    face = region in ("head", "mouth")
    upper = region in ("torso", "chest", "arm")
    legs = region in ("thigh", "shin")
    skin = np.isin(swatch, [4, 5, 6, 7, 20, 22, 23])
    if face or region == "hand":
        skin |= value > .33
    if name == "Female_A":
        skin |= np.isin(swatch, [37, 38, 39])
    if name == "Female_E" and region == "arm":
        skin |= np.isin(swatch, [99, 114])
    if name == "Male_B":
        skin |= np.isin(swatch, [36, 37, 38, 53])
    if name == "Male_C":
        skin |= (swatch == 52) | ((region == "arm") & (swatch != 71))
    if name == "Female_C" and region == "arm":
        skin |= swatch == 39

    flesh = mix([.278, .288, .315], [.708, .769, .706], np.clip((value - .14) / .67, 0, 1))
    if face:
        flesh += [.052, .057, .032]
    elif name == "Female_B":
        flesh = mix(flesh, [.738, .708, .604], .18)
    bruised = np.isin(swatch, [4, 5, 20, 52])
    flesh = mix(flesh, [.338, .228, .267], bruised * .46)
    if face or region == "hand":
        paint = mix([.094, .088, .111], [.295, .236, .227], np.minimum(1, value * 3.1))
        paint[74] *= .51
        if region == "mouth":
            paint[[32, 47, 91, 95]] = [.32, .125, .105]
    else:
        dye = DYES[name]
        if legs:
            dye = (.58, .51, .408) if name == "Female_B" else (.235, .278, .308)
        if region == "foot":
            dye = (.29, .265, .22)
        paint = np.asarray(dye) * (.39 + .86 * value[:, None])
        if name == "Female_A" and (upper or region == "thigh"):
            scale = .44 + 1.62 * value[:, None]
            paint = np.asarray(dye) * scale
        elif name == "Male_D" and upper:
            paint = np.asarray(dye) * (.49 + 1.42 * value[:, None])
        elif name == "Female_B" and upper:
            paint[value < .24] = np.asarray(dye) * (.63 + value[value < .24, None])
        elif name == "Female_E" and not upper:
            paint = mix([.16, .18, .20], [.30, .31, .30], value)
        elif not upper or name == "Male_B":
            dark = value < .32
            paint[dark] = [.10, .125, .159] + value[dark, None] * [.54, .56, .52]
        if region == "chest" and name in ("Female_C", "Female_D", "Male_A"):
            paint = mix(paint, [.138, .17, .19], np.isin(swatch, [1, 35, 42, 67, 74]) * .73)
        if upper and name not in ("Male_B", "Male_C"):
            fade = 1 if name in ("Female_A", "Female_B", "Male_D") else ramp(value, .16, .42)
            paint = mix(paint, [.785, .761, .647], fade * (.24 if region == "arm" else .13))

    paint[skin] = flesh[skin]
    if region == "chest":
        # A stain baked into the projected map alone would show on the back.
        paint = mix(paint, [.29, .126, .114], ramp(value, .30, .68) * .19)
    if name == "Male_B" and region == "chest":
        paint[[2, 3, 4, 22, 34, 43, 70]] = [.31, .132, .128]
        paint[[37, 38]] = [.65, .592, .452]
    if legs and name == "Male_B":
        paint[value > .49] = [.415, .449, .413] * (.51 + .57 * value[value > .49, None])
    if legs and name == "Female_C":
        paint[swatch != 74] = mix([.212, .252, .283], [.39, .443, .47], value[swatch != 74])
        paint[[6, 7]] = [.32, .22, .21]
    if name == "Male_C" and face:
        paint[[35, 36]] = [.71, .641, .509]
    if face:
        paint[222] = [.968, .935, .762]
    return np.clip(paint + [.011, .013, .012], 0, 1) ** 2


def palette(name, values, glb):
    colours = np.stack([grade(name, region, values) for region in REGIONS])
    # The far prisms have no UVs. Reserve an extra column with each region's
    # mean linear colour, sampled from the character wearing these clothes.
    doc, binary = read_glb(glb)
    attrs = doc["meshes"][0]["primitives"][0]["attributes"]
    x, y, _ = numeric_attribute(doc, binary, attrs["POSITION"]).T
    x = abs(x)
    u, v = np.floor(numeric_attribute(doc, binary, attrs["TEXCOORD_0"]).T * 16).astype(int) % 16
    region = np.select([(x < 14) & (y > 141), x > 63.5, x > 21, y > 94, y > 50, y > 11],
                       ["head", "hand", "arm", "torso", "thigh", "shin"], default="foot")
    far = []
    for row, label in zip(colours, REGIONS):
        area = {"mouth": "head", "chest": "torso"}.get(label, label)
        far.append(row[(u + 16 * v)[region == area]].mean(axis=0))
    linear = np.concatenate((colours, np.array(far)[:, None]), axis=1)
    return np.where(linear < .0031308, linear * 12.92, 1.055 * linear ** (1 / 2.4) - .055)


def wear():
    # An oblique 2 m projection over the undeformed body. Low frequencies
    # break up large panels, high-pass grain keeps the edges of stains rough.
    rng = np.random.default_rng(42)
    noise = rng.normal(size=(256, 256))
    broad = gaussian_filter(noise, (6, 10), mode="wrap")
    flecks = gaussian_filter(noise, (2, 1), mode="wrap")
    grain = noise - gaussian_filter(noise, 1, mode="wrap")
    field = .5 + .068 * broad / broad.std() + .062 * flecks / flecks.std() + .022 * grain
    edge = ramp(field, .43, .49) + ramp(field, .56, .61) - 1
    light = .906 + .34 * (field - .5) + .039 * edge + .009 * grain
    y, x = (np.indices(noise.shape) + .5) * (200 / 256)
    x, y = x - 100, y - 12
    mud = np.maximum(1 - ramp(y, 3, 49), .46 * (1 - ramp(abs(y - 94), 0, 26)))
    colour = mix(light[..., None], [.82, .726, .60], mud * ramp(field, .29, .66))
    # Keep blood around the mouth in its own palette row. The same part of
    # this projection also covers the collar and the back of the shoulders.
    mottling = .5 + .058 * flecks / flecks.std() + .036 * grain - .04 * broad / broad.std()
    bruises = ramp(mottling, .53, .63) * ramp(y, 96, 142)
    colour = mix(colour, [.8, .615, .661], bruises * .84)
    hands = ramp(abs(x) + 21 * (field - .5), 57, 78)
    stain = hands * ramp(mottling, .32, .59)
    return mix(colour, [.696, .38, .395], stain)


def main():
    sources = json.loads((ZOMBIES / "sources.json").read_text(encoding="utf-8"))
    source = ZOMBIES / "source/zcolors.png"
    if hashlib.sha256(source.read_bytes()).hexdigest() != sources["files"][source.name]["sha256"]:
        raise ValueError(f"Unexpected source palette: {source}")
    values = swatch_values(source)
    output = ZOMBIES / "paint"
    output.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as temp:
        stage = Path(temp)

        def save(filename, rgb):
            if not np.isfinite(rgb).all():
                raise ValueError(f"Invalid colours for {filename}")
            path = stage / filename
            Image.fromarray(np.rint(rgb.clip(0, 1) * 255).astype(np.uint8)).save(path)
            return hashlib.sha256(path.read_bytes()).hexdigest()

        manifest = {"version": 1, "wear_sha256": save("wear.png", wear()), "models": {}}
        for name in DYES:
            model = ZOMBIES / "models" / f"Zombie{name}.glb"
            glb = model.read_bytes()
            digest = hashlib.sha256(glb).hexdigest()
            if digest != sources["outputs"][f"models/{model.name}"]["sha256"]:
                raise ValueError(f"Unexpected stock model: {model}")
            manifest["models"][model.name] = {
                "source_sha256": digest,
                "palette_sha256": save(model.stem + ".png", palette(name, values, glb)),
            }
        record = stage / "manifest.json"
        record.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        publish_files({output / path.name: path for path in [*stage.glob("*.png"), record]})
    print(f"Published {len(DYES)} palettes and wear.png in {output}")


if __name__ == "__main__":
    main()
