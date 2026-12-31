#!/usr/bin/env python3
"""Summarize local internal campaign recordings, or follow one zombie across time."""

import argparse
import csv
import math
from collections import Counter
from pathlib import Path
from statistics import median

import zstandard


def latest(path):
    if path.is_file():
        return path
    if (path / "events.csv.zst").is_file():
        return path / "events.csv.zst"
    files = path.glob("campaign-*/events.csv.zst")
    try:
        return max(files, key=lambda p: p.stat().st_mtime_ns)
    except ValueError:
        raise ValueError(f"No campaign traces in {path}") from None


def records(path):
    with zstandard.open(path, "rt", encoding="utf-8", newline="") as stream:
        if stream.readline().strip() not in ("# gd-campaign-trace-v1", "# gd-campaign-trace-v2"):
            raise ValueError("Unsupported campaign trace format")
        reader = csv.DictReader(stream)
        for row in reader:
            if row["tick"].startswith("# end "):
                if row["tick"] != "# end dropped=0 capped=0":
                    print("WARNING  Incomplete recording", row["tick"][6:])
                return
            if None in row or None in row.values():
                raise ValueError(f"Malformed record at line {reader.line_num + 1}")
            yield row
        print("WARNING  Recording still open or interrupted. Only recorded events are counted.")


def detail(row):
    if row["reason"] == "rays":
        points = ("head", "chest", "pelvis", "left_shoulder", "right_shoulder", "left_knee", "right_knee",
                  "torso", "feet", "shoulder")
        return " ".join(f"{key}={row[key]}" for key in points if row.get(key))
    if row["noise"]:
        return f'{row["noise"]} {row["heard_db"]} dB at zombie'
    return "suspended" if row["suspended"] == "1" else row["reason"]


def label(row):
    return (f'M{row["mission"]} attempt {row["attempt"]}  {float(row["seconds"]):8.2f}s  '
            f'Z{row["zombie"]} P{row["player"] or "-"}')


def timeline(row):
    distance = ""
    if row["distance_m"]:
        distance = f'player=({row["px"]},{row["pz"]}) {float(row["distance_m"]):.1f} m'
        if row["in_view"] == "0":
            distance += " outside estimated FOV"
    target = ""
    if row["target_age_s"]:
        target = f' goal=({row["target_x"]},{row["target_z"]}) age={row["target_age_s"]}s'
    awareness = f'awareness={row["awareness"]} ' if row.get("awareness") else ""
    if row.get("observed"):
        awareness += f'observed={row["observed"]} '
    print(f'{label(row)}  {row["event"]:<8} {row["state"]:<18} {row["sight"]:<7} {awareness}{distance} '
          f'xz=({row["x"]},{row["z"]}){target} {detail(row)}')


def counts(values):
    return ", ".join(f"{k} {v}" for k, v in values.most_common()) or "none"


def summarize(rows, zombie=None, attempt=None):
    distances, farthest, losses, sounds = [], [], Counter(), Counter()
    seen, blind, target = set(), {}, {}
    sound_tick, audiences, largest = None, {}, None
    partial = offscreen = outside_range = views = unselected = reacquired = 0
    glimpses = ignored = 0
    longest = None
    attempts = set()
    for row in rows:
        if attempt is not None and int(row["attempt"]) != attempt:
            continue
        attempts.add(row["attempt"])
        if not row["zombie"]:
            continue
        actor = int(row["zombie"])
        if zombie is not None:
            if actor == zombie:
                timeline(row)
            continue
        event, now = row["event"], float(row["seconds"])
        key = (row["attempt"], actor)
        if event == "chase":
            distance = float(row["distance_m"])
            distances.append(distance)
            views += bool(row["in_view"])
            offscreen += row["in_view"] == "0"
            outside_range += bool(row["view_limit_m"]) and distance > float(row["view_limit_m"])
            unselected += row["interested"] == "0"
            farthest = sorted([*farthest, (distance, label(row), row["indoors"])], reverse=True)[:5]
        if event in ("heard", "follow", "radio"):
            sounds[event + (" " + row["noise"] if row["noise"] else "")] += 1
            if row["noise"]:
                if sound_tick != row["tick"]:
                    sound_tick = row["tick"]
                    audiences.clear()
                source = (row["noise"], row["nx"], row["ny"], row["nz"])
                count, maximum = audiences.get(source, (0, 0))
                distance = math.dist([float(row[k]) for k in ("x", "y", "z")], list(map(float, source[1:])))
                count, maximum = count + 1, max(distance, maximum)
                audiences[source] = (count, maximum)
                if largest is None or count > largest[0]:
                    largest = (count, now, row["noise"], row["source_db"], maximum)
        if row.get("observed") == "partial":
            glimpses += 1
            ignored += row["sight"] == "none"
        if row["state"] == "chasing" and row["sight"] == "partial" and event == "sight":
            partial += 1

        # A cached positive between slots is not a reacquisition. End a
        # measurement on a target change, attack, removal or new attempt.
        if key in blind:
            start, where = blind[key]
            longest = max(longest or (0, ""), (now - start, where))
        if target.get(key) != row["player"] or event == "removed" or row["state"] != "chasing":
            seen.discard(key)
            blind.pop(key, None)
            target.pop(key, None)
        if event == "removed" or row["state"] != "chasing":
            continue
        target[key] = row["player"]
        if event in ("sight", "chase") and row["sight"] != "none":
            if key in blind:
                reacquired += 1
                del blind[key]
            seen.add(key)
        elif row["sight"] == "none" and key in seen:
            seen.remove(key)
            reason = detail(row) or "other"
            losses[reason] += 1
            blind[key] = (now, label(row))

    if zombie is not None:
        return
    print(f"Attempts  {len(attempts)}    Chase starts  {len(distances)}")
    if distances:
        print(f"Chase distance  median {median(distances):.1f} m, max {max(distances):.1f} m, "
              f"{sum(d >= 50 for d in distances)} at least 50 m")
        print(f"Of {views} starts with a reported camera, {offscreen} outside its estimated field of view, "
              f"{outside_range} beyond the eyesight limit")
        print(f"{unselected} starts without prior snapshot interest")
        for distance, where, indoors in farthest:
            print(f'  {where}  {distance:.1f} m  {"indoors" if indoors == "1" else "outside"}')
    if glimpses:
        print(f"Partial sightings  {glimpses}    Without target update  {ignored}")
    print(f"Partial chase refreshes  {partial}    Reacquisitions  {reacquired}")
    print("Sight losses during pursuit ", counts(losses))
    if longest:
        print(f"Longest observed pursuit without sight  {longest[0]:.2f}s from {longest[1]}")
    print("Sound reactions ", counts(sounds))
    if largest:
        count, when, kind, db, distance = largest
        print(f"Largest sound response  {count} reactions to {kind} ({float(db):g} dB) at {when:.2f}s, "
              f"farthest {distance:.1f} m")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path, help="events.csv.zst, session directory or parent (uses latest session)")
    parser.add_argument("--zombie", type=int, help="show this actor's timeline instead of statistics")
    parser.add_argument("--attempt", type=int, help="restrict to one deployment")
    args = parser.parse_args()
    try:
        path = latest(args.path)
        print(path)
        summarize(records(path), args.zombie, args.attempt)
    except (OSError, ValueError, KeyError, zstandard.ZstdError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
