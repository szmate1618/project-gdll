#!/usr/bin/env python3
"""Create synthesized effects, ambience and car radio without downloads or packages.

Recorded effects are copied separately from assets/audio by CMake.
Outputs belong in the build tree. Replace them using the viewer's --audio-dir.
"""

import argparse
import array
import math
from pathlib import Path
import random
import sys
import wave


RATE = 24000
TAU = 2 * math.pi


def car_radio() -> array.array:
    """Human Music FM. The receiver appears to think a woof answers a beep."""
    # One character per 190 ms. Capitals hold the sound much too long.
    # The replies lag, interrupt, get stuck, then try the first idea again.
    broadcast = (
        "b..b....w......b..b....w......b..b..........w....."
        "b..b....w.w....b..b....W......b..b....b..b....w..."
        "b..b....w......b..b....w......b..b....w......w.w.."
        "B........w.....B........w.....B.....bb...W........"
        "b..b....w......b..b....w......b..b....w..........b"
        "bbbb.b.....w........W......w.....b..b.....w......."
    )
    slot = round(.19 * RATE)
    samples = array.array("h", [0]) * (slot * len(broadcast))
    rng = random.Random(1010)
    for index, sound in enumerate(broadcast):
        if sound == ".":
            continue
        duration = {"b": .115, "B": .76, "w": .29, "W": .59}[sound]
        count = round(duration * RATE)
        phase = 0.0
        for i in range(count):
            t = i / RATE
            u = i / (count - 1)
            if sound in "bB":
                # The exact same cheap oscillator, even on the fifth retry.
                phase = TAU * 583 * t
                envelope = min(1, i / 180, (count - 1 - i) / 400)
                value = .24 * envelope * (math.sin(phase) + .09 * math.sin(2 * phase))
            else:
                # A round, pitch-bent vowel with a short breathy tail.
                pitch = 98 + 85 * math.sin(math.pi * u ** .6) ** 3 - 25 * u
                phase += TAU * pitch / RATE
                vowel = math.sin(phase) + .5 * math.sin(2 * phase) + .32 * math.sin(3 * phase)
                breath = rng.uniform(-1, 1) * u ** 4
                value = math.sin(math.pi * u) ** 2 * (.43 * vowel + .28 * breath)
            samples[index * slot + i] = round(32767 * value)
    return samples


def write_wave(destination: Path, channels: int, samples: array.array) -> None:
    if sys.byteorder != "little":
        samples.byteswap()
    temporary = destination.with_suffix(".wav.tmp")
    with wave.open(str(temporary), "wb") as output:
        output.setnchannels(channels)
        output.setsampwidth(2)
        output.setframerate(RATE)
        output.writeframes(samples.tobytes())
    temporary.replace(destination)


def wind() -> array.array:
    """Stereo gusts. Two low-pass stages keep air movement out of the treble."""
    rng = random.Random(8)
    samples = array.array("h")
    fast, slow, bass = [0.] * 2, [0.] * 2, [0.] * 2
    for frame in range(30 * RATE):
        t = frame / RATE
        # The channels share the main swells. Shorter eddies drift across them.
        swell = .38 + .18 * math.sin(TAU * t / 10) + .13 * math.sin(TAU * t / 6)
        fade = min(1., t, 30 - t)
        for side in range(2):
            gust = swell * (1 + .26 * math.sin(TAU * t / 2.5 + side))
            fast[side] += .11 * (rng.uniform(-1, 1) - fast[side])
            slow[side] += .055 * (fast[side] - slow[side])
            bass[side] += .015 * (slow[side] - bass[side])
            samples.append(round(32767 * fade * gust * (slow[side] - bass[side])))
    return samples


def create_audio_assets(directory: Path) -> None:
    directory.mkdir(parents=True, exist_ok=True)
    write_wave(directory / "car_radio.wav", 1, car_radio())
    write_wave(directory / "wind.wav", 2, wind())
    for name, duration, seed in (("landing", .4, 1), ("explosion", 1.2, 12)):
        rng = random.Random(seed)
        low = 0.
        samples = array.array("h")
        for frame in range(round(duration * RATE)):
            t = frame / RATE
            fade = min(1.0, t * 100, (duration - t) * 100)
            noise = rng.uniform(-1, 1)
            low = 0.94 * low + 0.06 * noise
            if name == "landing":
                value = (0.8 * low + 0.3 * math.sin(TAU * 55 * t)) * math.exp(-13 * t)
            else:
                value = (2.4 * low + .35 * noise + .6 * math.sin(TAU * 45 * t)) * math.exp(-6 * t)
            samples.append(round(max(-1, min(1, value * fade)) * 32767))
        write_wave(directory / f"{name}.wav", 1, samples)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    create_audio_assets(parser.parse_args().output)
